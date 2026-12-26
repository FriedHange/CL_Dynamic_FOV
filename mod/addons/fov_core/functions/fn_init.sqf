if (!hasInterface) exitWith {};

DFOV_dllReady = false;

private _tryPing = {
    params ["_attempt", "_tryPingFn"];

    private _response = "dynamic_fov" callExtension ["ping", []];
    _response params [["_res", "", [""]], ["_returnCode", -1, [0]], ["_errorCode", -1, [0]]];

    private _isOk = (_errorCode isEqualTo 0)
        && {_returnCode isEqualTo 0}
        && {(_res select [0, 3]) isEqualTo "OK:"}
        && {(_res find "SIG_NOT_FOUND") isEqualTo -1};

    if (_isOk) exitWith {
        DFOV_dllReady = true;
        DFOV_lastState = [];
        DFOV_isAds = false;
        DFOV_opticsTime = -10;
        DFOV_zoomTempSince = -1;
        DFOV_lastMirrorVehType = "";
        diag_log format ["[DFOV] Native extension active (%1, attempt=%2).", _res, _attempt];

        [] call DFOV_fnc_pushConfig;
        [] call DFOV_fnc_evaluateState;

        private _attachOpticsEh = {
            params ["_unit"];
            if (isNull _unit) exitWith {};
            if (!isNil "DFOV_opticsEhId" && {DFOV_opticsEhId >= 0}) then {
                _unit removeEventHandler ["OpticsSwitch", DFOV_opticsEhId];
            };
            DFOV_opticsEhId = _unit addEventHandler ["OpticsSwitch", {
                _this call DFOV_fnc_onOptics;
            }];
        };

        [player] call _attachOpticsEh;

        if (!isNil "DFOV_respawnEhId" && {DFOV_respawnEhId >= 0}) then {
            player removeEventHandler ["Respawn", DFOV_respawnEhId];
        };

        DFOV_respawnEhId = player addEventHandler ["Respawn", {
            params ["_newUnit"];
            DFOV_opticsEhId = -1;
            DFOV_isAds = false;
            DFOV_opticsTime = -10;
            DFOV_zoomTempSince = -1;
            DFOV_lastState = [];
            DFOV_lastMirrorVehType = "";
            if (!isNull _newUnit) then {
                DFOV_opticsEhId = _newUnit addEventHandler ["OpticsSwitch", {
                    _this call DFOV_fnc_onOptics;
                }];
            };
            [] call DFOV_fnc_evaluateState;
        }];

        if (!isNil "DFOV_pfhId" && {DFOV_pfhId >= 0}) then {
            [DFOV_pfhId] call CBA_fnc_removePerFrameHandler;
        };

        DFOV_pfhId = [{
            [] call DFOV_fnc_evaluateState;
        }, 0] call CBA_fnc_addPerFrameHandler;
    };

    if (_attempt < 10) exitWith {
        [_tryPingFn, [_attempt + 1, _tryPingFn], 0.25] call CBA_fnc_waitAndExecute;
    };

    DFOV_dllReady = false;
    diag_log format [
        "[DFOV] Native extension unavailable or signature missing after %1 attempts (res=%2, rc=%3, err=%4). Disabling DLL calls.",
        _attempt,
        _res,
        _returnCode,
        _errorCode
    ];
};

[{
    !isNull player
}, {
    params ["_tryPingFn"];
    [1, _tryPingFn] call _tryPingFn;
}, [_tryPing]] call CBA_fnc_waitUntilAndExecute;
