if (!hasInterface) exitWith {};
if (!(missionNamespace getVariable ["DFOV_dllReady", false])) exitWith {};

params ["_unit", "_isADS"];

if (_unit isNotEqualTo player) exitWith {};

DFOV_isAds = _isADS;
DFOV_opticsTime = diag_tickTime;

[] call DFOV_fnc_evaluateState;
