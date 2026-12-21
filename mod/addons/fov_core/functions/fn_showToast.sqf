if (!hasInterface) exitWith {};

params [["_text", "", [""]]];

if (_text isEqualTo "") exitWith {};

if (!isNil "CBA_fnc_notify") then {
    [[[_text, 1.0, [0.95, 0.97, 1, 1]]], true] call CBA_fnc_notify;
} else {
    "DFOV_ToastLayer" cutText [format ["<t size='0.9' shadow='1' color='#F2F7FF'>%1</t>", _text], "PLAIN DOWN", 0.15, true, true];
    [{
        "DFOV_ToastLayer" cutFadeOut 0.25;
    }, [], 1.5] call CBA_fnc_waitAndExecute;
};
