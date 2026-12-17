"""Probe the native Direct3D features Apex needs before configuring CMake."""

from contextlib import contextmanager
import ctypes as ct
import sys
from uuid import UUID


_HRESULT = ct.c_int32
_UINT = ct.c_uint32
_PTR = ct.c_void_p
_OUT = ct.POINTER(_PTR)
_SYSTEM32 = 0x800  # LOAD_LIBRARY_SEARCH_SYSTEM32
_DXGI_ERROR_NOT_FOUND = 0x887A0002
_FACTORY1 = UUID("770aae78-f26f-4dba-a829-253c83d1b387")
_DEVICE12 = UUID("189819f1-1db6-4b57-be54-1821339b85f7")


class _AdapterDesc1(ct.Structure):
    _fields_ = [
        ("description", ct.c_uint16 * 128),
        ("vendor_id", _UINT), ("device_id", _UINT), ("subsystem_id", _UINT), ("revision", _UINT),
        ("video_bytes", ct.c_size_t), ("system_bytes", ct.c_size_t), ("shared_bytes", ct.c_size_t),
        ("luid_low", _UINT), ("luid_high", ct.c_int32), ("flags", _UINT),
    ]


class _D3D12Options(ct.Structure):
    _fields_ = [(name, _UINT) for name in (
        "double_precision", "logic_ops", "min_precision", "tiled_resources",
        "resource_binding_tier", "ps_stencil_ref", "typed_uav", "raster_ordered_views",
        "conservative_raster", "gpu_address_bits", "standard_swizzle", "cross_node_sharing",
        "cross_adapter_texture", "vp_rt_array_index", "resource_heap_tier",
    )]


def _function(dll, name, *arguments):
    method = getattr(dll, name)
    method.argtypes = arguments
    method.restype = _HRESULT
    return method


def _library(name):
    try:
        return ct.WinDLL(name, winmode=_SYSTEM32)
    except OSError:
        return None


def _com(pointer, slot, result, *arguments):
    table = ct.cast(pointer, ct.POINTER(ct.POINTER(_PTR)))[0]
    method = ct.WINFUNCTYPE(result, _PTR, *arguments)(table[slot])
    return lambda *values: method(pointer, *values)


@contextmanager
def _owned(pointer):
    try:
        yield pointer
    finally:
        if pointer:
            _com(pointer, 2, _UINT)()  # IUnknown::Release


def _guid(uuid):
    return (_UINT * 4).from_buffer_copy(uuid.bytes_le)


def _supports_dx12_os(build, revision):
    if build < 18363:
        return False
    if build == 18363:
        return revision >= 1350
    return build not in (19041, 19042) or revision >= 789


def _dx12_os():
    import winreg

    version = sys.getwindowsversion()
    build = version.platform_version[2]
    revision = 0
    if build in (18363, 19041, 19042):
        try:
            with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\Microsoft\Windows NT\CurrentVersion",
                                0, winreg.KEY_READ | winreg.KEY_WOW64_64KEY) as key:
                revision = int(winreg.QueryValueEx(key, "UBR")[0])
        except OSError:
            pass
    return version.platform_version[0] >= 10 and _supports_dx12_os(build, revision)


def _supports_dx12(create, adapter):
    device = _PTR()
    with _owned(device):
        if create(adapter, 0xC000, _guid(_DEVICE12), ct.byref(device)) < 0:
            return False
        # ID3D12Device::CheckFeatureSupport. Keep these limits aligned with
        # inspectAdapterFeatures in the JSD native renderer.
        check = _com(device, 13, _HRESULT, _UINT, _PTR, _UINT)
        shader = _UINT(0x66)
        options = _D3D12Options()
        return (check(7, ct.byref(shader), ct.sizeof(shader)) >= 0 and shader.value >= 0x66 and
                check(0, ct.byref(options), ct.sizeof(options)) >= 0 and options.resource_binding_tier >= 3)


def _supports_dx11(create, adapter):
    # Supplying a hardware DXGI adapter requires D3D_DRIVER_TYPE_UNKNOWN.
    levels = (_UINT * 2)(0xB100, 0xB000)
    actual = _UINT()
    return create(adapter, 0, None, 0, levels, len(levels), 7, None, ct.byref(actual), None) >= 0 and actual.value >= 0xB000


def detect_direct3d():
    """Return 12 or 11 for the best eligible hardware, or None on a build-only host."""
    if sys.platform != "win32" or (dxgi := _library("dxgi.dll")) is None:
        return None
    d3d12 = _library("d3d12.dll") if _dx12_os() else None
    d3d11 = _library("d3d11.dll")
    create_factory = _function(dxgi, "CreateDXGIFactory1", _PTR, _OUT)
    create12 = _function(d3d12, "D3D12CreateDevice", _PTR, _UINT, _PTR, _OUT) if d3d12 else None
    create11 = _function(d3d11, "D3D11CreateDevice", _PTR, _UINT, _PTR, _UINT, ct.POINTER(_UINT),
                         _UINT, _UINT, _OUT, ct.POINTER(_UINT), _OUT) if d3d11 else None
    factory = _PTR()
    fallback = None
    with _owned(factory):
        if create_factory(_guid(_FACTORY1), ct.byref(factory)) < 0:
            return None
        enumerate_adapter = _com(factory, 12, _HRESULT, _UINT, _OUT)  # IDXGIFactory1::EnumAdapters1
        index = 0
        while True:
            adapter = _PTR()
            with _owned(adapter):
                result = enumerate_adapter(index, ct.byref(adapter))
                if result & 0xFFFFFFFF == _DXGI_ERROR_NOT_FOUND:
                    return fallback
                if result < 0:
                    raise OSError(f"Could not enumerate DXGI adapter {index} (0x{result & 0xFFFFFFFF:08X})")
                index += 1
                desc = _AdapterDesc1()
                if _com(adapter, 10, _HRESULT, ct.POINTER(_AdapterDesc1))(ct.byref(desc)) < 0 or desc.flags & 2:
                    continue
                if create12 and _supports_dx12(create12, adapter):
                    return 12
                if fallback is None and create11 and _supports_dx11(create11, adapter):
                    fallback = 11
