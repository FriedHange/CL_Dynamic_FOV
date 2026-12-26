if (!hasInterface) exitWith {};
if (!(missionNamespace getVariable ["DFOV_dllReady", false])) exitWith {};

private _args = [
    missionNamespace getVariable ["DFOV_enabled", true],
    missionNamespace getVariable ["DFOV_hFov", 90],
    missionNamespace getVariable ["DFOV_unlockHV", false],
    missionNamespace getVariable ["DFOV_vFov", 60],
    missionNamespace getVariable ["DFOV_adsMode", 0],
    missionNamespace getVariable ["DFOV_adsFovOffset", -10],
    missionNamespace getVariable ["DFOV_adsFixedFov", 70],
    missionNamespace getVariable ["DFOV_disableRmbZoom", false],
    missionNamespace getVariable ["DFOV_lerpMs", 150],
    missionNamespace getVariable ["DFOV_dynamicLerpMs", 250],
    missionNamespace getVariable ["DFOV_vehiclePipMode", 0],
    missionNamespace getVariable ["DFOV_overrideMirrorDist", false],
    missionNamespace getVariable ["DFOV_mirrorViewDist", 250],
    missionNamespace getVariable ["DFOV_overrideVehPipFov", false],
    missionNamespace getVariable ["DFOV_pipFovMirror", 75],
    missionNamespace getVariable ["DFOV_pipFovGround", 75],
    missionNamespace getVariable ["DFOV_pipFovAir", 75]
];

private _response = "dynamic_fov" callExtension ["set_config", _args];
_response params [["_res", "", [""]], ["_returnCode", -1, [0]], ["_errorCode", -1, [0]]];
if (_errorCode isNotEqualTo 0 || {_returnCode isNotEqualTo 0}) then {
    diag_log format [
        "[DFOV] set_config failed (res=%1, rc=%2, err=%3, args=%4).",
        _res,
        _returnCode,
        _errorCode,
        _args
    ];
};
