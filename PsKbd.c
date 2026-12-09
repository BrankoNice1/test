// PsKbd: virtual HID keyboard (KMDF + VHF). Link with VhfKm.lib and wdmsec.lib
#include <ntddk.h>
#include <wdf.h>
#include <wdmsec.h>
#include <vhf.h>

#define IOCTL_PSKBD_REPORT CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_WRITE_DATA)

// Report: [modifiers][reserved][key1..key6]
static UCHAR ReportDesc[] = {
    0x05,0x01, 0x09,0x06, 0xA1,0x01,
    0x05,0x07, 0x19,0xE0, 0x29,0xE7, 0x15,0x00, 0x25,0x01,
    0x75,0x01, 0x95,0x08, 0x81,0x02,
    0x95,0x01, 0x75,0x08, 0x81,0x01,
    0x95,0x06, 0x75,0x08, 0x15,0x00, 0x25,0x65,
    0x19,0x00, 0x29,0x65, 0x81,0x00,
    0xC0
};

typedef struct { VHFHANDLE Vhf; } DEVICE_CTX;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CTX, GetCtx)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD EvtDeviceAdd;
EVT_WDF_OBJECT_CONTEXT_CLEANUP EvtCleanup;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL EvtIoctl;

VOID EvtCleanup(WDFOBJECT Device)
{
    DEVICE_CTX *ctx = GetCtx(Device);
    if (ctx->Vhf) VhfDelete(ctx->Vhf, TRUE);
}

VOID EvtIoctl(WDFQUEUE Queue, WDFREQUEST Request, size_t OutLen, size_t InLen, ULONG Code)
{
    DEVICE_CTX *ctx = GetCtx(WdfIoQueueGetDevice(Queue));
    PVOID buf;
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    UNREFERENCED_PARAMETER(OutLen);

    if (Code == IOCTL_PSKBD_REPORT) {
        if (InLen != 8) {
            status = STATUS_INVALID_PARAMETER;
        } else {
            status = WdfRequestRetrieveInputBuffer(Request, 8, &buf, NULL);
            if (NT_SUCCESS(status)) {
                HID_XFER_PACKET pkt = {0};
                pkt.reportBuffer = (PUCHAR)buf;
                pkt.reportBufferLen = 8;
                status = VhfReadReportSubmit(ctx->Vhf, &pkt);
            }
        }
    }
    WdfRequestComplete(Request, status);
}

NTSTATUS EvtDeviceAdd(WDFDRIVER Driver, PWDFDEVICE_INIT Init)
{
    DECLARE_CONST_UNICODE_STRING(devName, L"\\Device\\PsKbd");
    DECLARE_CONST_UNICODE_STRING(linkName, L"\\DosDevices\\PsKbd");
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_IO_QUEUE_CONFIG queue;
    VHF_CONFIG vhf;
    WDFDEVICE device;
    NTSTATUS status;
    UNREFERENCED_PARAMETER(Driver);

    status = WdfDeviceInitAssignName(Init, &devName);
    if (!NT_SUCCESS(status)) return status;

    // Only admins and SYSTEM can open the device
    status = WdfDeviceInitAssignSDDLString(Init, &SDDL_DEVOBJ_SYS_ALL_ADM_ALL);
    if (!NT_SUCCESS(status)) return status;

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr, DEVICE_CTX);
    attr.EvtCleanupCallback = EvtCleanup;
    status = WdfDeviceCreate(&Init, &attr, &device);
    if (!NT_SUCCESS(status)) return status;

    VHF_CONFIG_INIT(&vhf, WdfDeviceWdmGetDeviceObject(device), sizeof(ReportDesc), ReportDesc);
    status = VhfCreate(&vhf, &GetCtx(device)->Vhf);
    if (!NT_SUCCESS(status)) return status;
    status = VhfStart(GetCtx(device)->Vhf);
    if (!NT_SUCCESS(status)) return status;

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchSequential);
    queue.EvtIoDeviceControl = EvtIoctl;
    status = WdfIoQueueCreate(device, &queue, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
    if (!NT_SUCCESS(status)) return status;

    return WdfDeviceCreateSymbolicLink(device, &linkName);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, EvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
