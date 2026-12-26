if (!hasInterface) exitWith {};

DFOV_dllReady = false;
DFOV_opticsEhId = -1;
DFOV_respawnEhId = -1;
DFOV_pfhId = -1;
DFOV_isAds = false;
DFOV_opticsTime = -10;
DFOV_zoomTempSince = -1;
DFOV_lastState = [];
DFOV_lastMirrorVehType = "";
DFOV_mirrorCache = createHashMap;

private _onSettingChanged = {
    [] call DFOV_fnc_pushConfig;
    DFOV_lastState = [];
    [] call DFOV_fnc_evaluateState;
};

private _catGeneral = ["Dynamic FOV", "1. General"];
private _catProfiles = ["Dynamic FOV", "2. Camera & Vehicle FOV"];
private _catPip = ["Dynamic FOV", "3. Vehicle PiP & Mirrors"];
private _catAds = ["Dynamic FOV", "4. Aiming & Right-Click Zoom"];
private _catDynamic = ["Dynamic FOV", "5. Sprint & Freelook FOV"];

[
    "DFOV_enabled",
    "CHECKBOX",
    ["Enable Dynamic FOV", "Master switch for Dynamic FOV. Turn off at any time to compare directly against vanilla Arma 3 FOV."],
    _catGeneral,
    true,
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_disableInArsenal",
    "CHECKBOX",
    ["Disable in Virtual Arsenal & Eden", "Suspend Dynamic FOV while Virtual Arsenal, ACE Arsenal, or Eden Editor is open. Resumes automatically on close or in Arsenal Try mode."],
    _catGeneral,
    true,
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_hFov",
    "SLIDER",
    ["Base Horizontal FOV", "Main horizontal field of view in degrees, from 60 to 135. Default is 90. Used for first-person infantry and any view set to Match Base FOV."],
    _catGeneral,
    [60, 135, 90, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_lerpMs",
    "SLIDER",
    ["View Transition Smoothing", "Transition duration in milliseconds, from 0 to 1000. Default is 150. Smooths changes between camera profiles and 1x sights. Magnified and vehicle scopes always snap at 0 ms."],
    _catGeneral,
    [0, 1000, 150, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_unlockHV",
    "CHECKBOX",
    ["Custom Vertical FOV", "Off by default. When disabled, vertical FOV is calculated automatically from your monitor aspect ratio with zero stretching. Enable only to apply Manual Vertical FOV."],
    _catGeneral,
    false,
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_vFov",
    "SLIDER",
    ["Manual Vertical FOV", "Manual vertical field of view in degrees, from 40 to 120. Default is 60. Only active while Custom Vertical FOV is enabled."],
    _catGeneral,
    [40, 120, 60, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_useBase3pp",
    "CHECKBOX",
    ["Third-Person: Match Base FOV", "When enabled, third-person external view uses Base Horizontal FOV instead of the Third-Person FOV slider."],
    _catProfiles,
    false,
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_hFov3pp",
    "SLIDER",
    ["Third-Person FOV", "Horizontal field of view in degrees for third-person external view on foot or in vehicles, from 60 to 135. Default is 90."],
    _catProfiles,
    [60, 135, 90, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_useBaseGround",
    "CHECKBOX",
    ["Ground Vehicles: Match Base FOV", "When enabled, ground vehicles and boats use Base Horizontal FOV instead of the Ground Vehicle Cockpit FOV slider."],
    _catProfiles,
    false,
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_hFovGround",
    "SLIDER",
    ["Ground Vehicle Cockpit FOV", "Horizontal field of view in degrees inside car, tank, and boat cockpits or driver views, from 60 to 135. Default is 95."],
    _catProfiles,
    [60, 135, 95, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_useBaseAir",
    "CHECKBOX",
    ["Air Vehicles: Match Base FOV", "When enabled, helicopters and aircraft use Base Horizontal FOV instead of the Air Vehicle Cockpit FOV slider."],
    _catProfiles,
    false,
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_hFovAir",
    "SLIDER",
    ["Air Vehicle Cockpit FOV", "Horizontal field of view in degrees inside helicopter and jet cockpits, from 60 to 135. Default is 105."],
    _catProfiles,
    [60, 135, 105, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_useBaseUav",
    "CHECKBOX",
    ["UAV & Drones: Match Base FOV", "When enabled, connected UAV and drone views use Base Horizontal FOV instead of the UAV & Drone FOV slider."],
    _catProfiles,
    false,
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_hFovUav",
    "SLIDER",
    ["UAV & Drone FOV", "Horizontal field of view in degrees while viewing a connected UAV or drone, from 60 to 135. Default is 90."],
    _catProfiles,
    [60, 135, 90, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_vehiclePipMode",
    "LIST",
    ["Vehicle Mirrors & PiP Rendering", "Choose which vehicle PiP feeds render. All Vehicle PiP Enabled keeps everything on. Disable Mirrors Only skips vehicle side and rear-view mirrors to save FPS while keeping tank, APC, and aircraft camera screens active. Disable All Vehicle PiP skips all vehicle mirrors and cockpit screens for maximum FPS while keeping infantry weapon PiP scopes active. Newly entered vehicles show blank skipped feeds while already-rendered feeds freeze until exit or reload."],
    _catPip,
    [
        [0, 1, 2],
        ["All Vehicle PiP Enabled", "Disable Mirrors Only", "Disable All Vehicle PiP"],
        0
    ],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_overrideMirrorDist",
    "CHECKBOX",
    ["Custom Mirror Render Distance", "Off by default. When enabled, limits vehicle mirror render distance to the Vehicle Mirror Render Distance slider without lowering other camera feeds."],
    _catPip,
    false,
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_mirrorViewDist",
    "SLIDER",
    ["Vehicle Mirror Render Distance", "Maximum draw distance in meters for vehicle mirrors, from 50 to 1500. Default is 250. Only active while Custom Mirror Render Distance is enabled."],
    _catPip,
    [50, 1500, 250, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_overrideVehPipFov",
    "CHECKBOX",
    ["Custom Vehicle PiP FOV", "Off by default. When enabled, overrides horizontal FOV on unzoomed vehicle mirrors and cockpit camera screens using the sliders below. Zoomed targeting pods and infantry weapon PiP scopes are never altered."],
    _catPip,
    false,
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_pipFovMirror",
    "SLIDER",
    ["Vehicle Mirror PiP FOV", "Horizontal field of view in degrees for vehicle mirror feeds, from 45 to 135. Default is 75. Only active while Custom Vehicle PiP FOV is enabled."],
    _catPip,
    [45, 135, 75, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_pipFovGround",
    "SLIDER",
    ["Ground Vehicle Screen PiP FOV", "Horizontal field of view in degrees for unzoomed ground vehicle camera screens, from 45 to 135. Default is 75. Only active while Custom Vehicle PiP FOV is enabled."],
    _catPip,
    [45, 135, 75, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_pipFovAir",
    "SLIDER",
    ["Air Vehicle Screen PiP FOV", "Horizontal field of view in degrees for unzoomed helicopter and aircraft camera screens, from 45 to 135. Default is 75. Only active while Custom Vehicle PiP FOV is enabled."],
    _catPip,
    [45, 135, 75, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_adsMode",
    "LIST",
    ["1x Sight Aiming Mode", "Only applies to iron sights and non-magnifying 1x sights that do not adjust FOV in ADS. Adjust From Hipfire adds or subtracts 1x Sight FOV Offset from active hipfire FOV. Fixed Aiming FOV uses Fixed 1x Sight FOV regardless of hipfire. Vanilla Engine FOV restores engine FOV. Any sight that adjusts or magnifies FOV in ADS always snaps to vanilla FOV."],
    _catAds,
    [
        [0, 1, 2],
        ["Adjust From Hipfire", "Fixed Aiming FOV", "Vanilla Engine FOV"],
        0
    ],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_adsFovOffset",
    "SLIDER",
    ["1x Sight FOV Offset", "Degrees added to or subtracted from active hipfire FOV when 1x Sight Aiming Mode is set to Adjust From Hipfire. Negative values lessen FOV, 0 matches hipfire, positive values add FOV. Range is -30 to 30 degrees. Default is -10. Only applies to iron sights and sights that do not adjust FOV in ADS."],
    _catAds,
    [-30, 30, -10, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_adsFixedFov",
    "SLIDER",
    ["Fixed 1x Sight FOV", "Constant horizontal FOV in degrees used when 1x Sight Aiming Mode is set to Fixed Aiming FOV. Range is 50 to 135 degrees. Default is 70. Only applies to iron sights and sights that do not adjust FOV in ADS."],
    _catAds,
    [50, 135, 70, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_disableRmbZoom",
    "CHECKBOX",
    ["Disable Right-Click Focus Zoom", "Off by default. When enabled, permanently disables temporary hold right-mouse FOV zoom in hipfire, cockpits, and 1x sights. Zoom steps inside magnified and vehicle scopes are never blocked."],
    _catAds,
    false,
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_sprintKick",
    "SLIDER",
    ["Sprint & Driving Speed FOV Boost", "Extra horizontal FOV in degrees added while sprinting on foot or driving ground vehicles at speed. Range is 0 to 35 degrees. Set to 0 to disable."],
    _catDynamic,
    [0, 35, 0, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_freelookBoost",
    "SLIDER",
    ["Freelook FOV Boost", "Extra horizontal FOV in degrees added while holding Alt to freelook. Range is 0 to 35 degrees. Set to 0 to disable."],
    _catDynamic,
    [0, 35, 0, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "DFOV_dynamicLerpMs",
    "SLIDER",
    ["Sprint & Freelook Smoothing", "Animation duration in milliseconds for sprint, driving speed, and freelook FOV boosts, from 0 to 1000. Default is 250. Smoothed separately from view transitions."],
    _catDynamic,
    [0, 1000, 250, 0],
    0,
    _onSettingChanged
] call CBA_fnc_addSetting;

[
    "Dynamic FOV",
    "DFOV_toggleEnabled",
    ["Toggle Mod On/Off", "Enable or disable Dynamic FOV immediately for instant A/B comparison against vanilla FOV."],
    {
        if (!(missionNamespace getVariable ["DFOV_dllReady", false])) exitWith {
            ["Dynamic FOV: Extension unavailable"] call DFOV_fnc_showToast;
            false
        };
        private _next = !(missionNamespace getVariable ["DFOV_enabled", true]);
        if (!isNil "CBA_settings_fnc_set") then {
            ["DFOV_enabled", _next, 0, "client"] call CBA_settings_fnc_set;
        };
        DFOV_enabled = _next;
        [] call DFOV_fnc_pushConfig;
        DFOV_lastState = [];
        [] call DFOV_fnc_evaluateState;
        [if (_next) then { "Dynamic FOV: ON" } else { "Dynamic FOV: OFF" }] call DFOV_fnc_showToast;
        true
    },
    {},
    [0, [false, false, false]]
] call CBA_fnc_addKeybind;

[
    "Dynamic FOV",
    "DFOV_quickFovUp",
    ["Quick FOV +5°", "Increase Base Horizontal FOV by 5 degrees, up to 135 degrees."],
    {
        if (!(missionNamespace getVariable ["DFOV_dllReady", false])) exitWith {
            ["Dynamic FOV: Extension unavailable"] call DFOV_fnc_showToast;
            false
        };
        private _next = ((missionNamespace getVariable ["DFOV_hFov", 90]) + 5) min 135;
        if (!isNil "CBA_settings_fnc_set") then {
            ["DFOV_hFov", _next, 0, "client"] call CBA_settings_fnc_set;
        };
        DFOV_hFov = _next;
        [] call DFOV_fnc_pushConfig;
        DFOV_lastState = [];
        [] call DFOV_fnc_evaluateState;
        [format ["FOV: %1°", round _next]] call DFOV_fnc_showToast;
        true
    },
    {},
    [0, [false, false, false]]
] call CBA_fnc_addKeybind;

[
    "Dynamic FOV",
    "DFOV_quickFovDown",
    ["Quick FOV -5°", "Decrease Base Horizontal FOV by 5 degrees, down to 60 degrees."],
    {
        if (!(missionNamespace getVariable ["DFOV_dllReady", false])) exitWith {
            ["Dynamic FOV: Extension unavailable"] call DFOV_fnc_showToast;
            false
        };
        private _next = ((missionNamespace getVariable ["DFOV_hFov", 90]) - 5) max 60;
        if (!isNil "CBA_settings_fnc_set") then {
            ["DFOV_hFov", _next, 0, "client"] call CBA_settings_fnc_set;
        };
        DFOV_hFov = _next;
        [] call DFOV_fnc_pushConfig;
        DFOV_lastState = [];
        [] call DFOV_fnc_evaluateState;
        [format ["FOV: %1°", round _next]] call DFOV_fnc_showToast;
        true
    },
    {},
    [0, [false, false, false]]
] call CBA_fnc_addKeybind;
