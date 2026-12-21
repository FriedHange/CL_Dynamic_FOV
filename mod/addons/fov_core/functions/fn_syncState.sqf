if (!hasInterface) exitWith {};
if (!(missionNamespace getVariable ["DFOV_dllReady", false])) exitWith {};

params [
    ["_mode", 0, [0]],
    ["_profileFov", 90, [0]],
    ["_dynOffset", 0, [0]],
    ["_zoomTemp", false, [false]],
    ["_bypass", false, [false]],
    ["_vehKind", 0, [0]]
];

private _clampedMode = (_mode max 0) min 2;
private _clampedVehKind = (_vehKind max 0) min 2;
"dynamic_fov" callExtension ["set_state", [_clampedMode, _profileFov, _dynOffset, _zoomTemp, _bypass, _clampedVehKind]];
