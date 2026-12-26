if (!hasInterface) exitWith {};
if (!(missionNamespace getVariable ["DFOV_dllReady", false])) exitWith {};

private _unit = player;
private _cam = cameraOn;
private _veh = vehicle _unit;
private _uav = getConnectedUAV _unit;
private _inUav = (!isNull _uav) && {_cam isEqualTo _uav};

// Safety auto-bypass for UI overlays, editors, Arsenal, Splendid Camera, map, and scripted cameras.
private _inArsenal = !(isNull (uiNamespace getVariable ["BIS_fnc_arsenal_display", displayNull]))
    || {!(isNull (missionNamespace getVariable ["BIS_fnc_arsenal_display", displayNull]))}
    || {!(isNull (uiNamespace getVariable ["BIS_fnc_arsenal_cam", objNull]))}
    || {!(isNull (missionNamespace getVariable ["BIS_fnc_arsenal_cam", objNull]))}
    || {!(isNull (uiNamespace getVariable ["ace_arsenal_display", displayNull]))}
    || {!(isNull (missionNamespace getVariable ["ace_arsenal_display", displayNull]))}
    || {!(isNull (missionNamespace getVariable ["ace_arsenal_camera", objNull]))}
    || {!(isNull (uiNamespace getVariable ["ace_arsenal_camera", objNull]))}
    || {!(isNull (findDisplay 313))}
    || {is3DEN};
private _disableInArsenal = missionNamespace getVariable ["DFOV_disableInArsenal", true];

private _bypass = (isNull _unit)
    || {!isNull (findDisplay 312)}
    || {!isNull (findDisplay 314)}
    || {_disableInArsenal && {_inArsenal}}
    || {!isNil "BIS_fnc_camera_cam" && {!isNull BIS_fnc_camera_cam}}
    || {visibleMap}
    || {!isNil "BIS_fnc_cinemaBorder_shown" && {BIS_fnc_cinemaBorder_shown}}
    || {(_cam isNotEqualTo _veh) && {!_inUav} && {!_inArsenal}};

// Stable ADS tracking: keep OpticsSwitch true through the transition until cameraView reaches GUNNER.
// While still in EXTERNAL (3PP) vehicle view, hold off optics mode switch so the 3PP camera never zooms before the scope opens.
if (!alive _unit || {_bypass}) then {
    DFOV_isAds = false;
};
private _isExternal = (cameraView isEqualTo "EXTERNAL");
if (DFOV_isAds && {cameraView isNotEqualTo "GUNNER"} && {(diag_tickTime - DFOV_opticsTime) > 0.5}) then {
    DFOV_isAds = false;
};
private _inOptics = if (_isExternal) then {
    false
} else {
    (cameraView isEqualTo "GUNNER") || {DFOV_isAds}
};

private _isPersonTurret = false;
if (!_inUav && {_veh isNotEqualTo _unit}) then {
    {
        if ((_x select 0) isEqualTo _unit) exitWith {
            _isPersonTurret = _x param [4, false];
        };
    } forEach (fullCrew _veh);
};

// Sync cached mirror renderTarget names whenever the player's vehicle class changes.
private _vehType = if (!_bypass && {!_inUav} && {_veh isNotEqualTo _unit}) then { typeOf _veh } else { "" };
if (_vehType isNotEqualTo (missionNamespace getVariable ["DFOV_lastMirrorVehType", ""])) then {
    DFOV_lastMirrorVehType = _vehType;
    private _mirrorCsv = "";
    if (_vehType isNotEqualTo "") then {
        if (isNil "DFOV_mirrorCache") then {
            DFOV_mirrorCache = createHashMap;
        };
        if (_vehType in DFOV_mirrorCache) then {
            _mirrorCsv = DFOV_mirrorCache get _vehType;
        } else {
            private _targets = [];
            private _rtRoot = configFile >> "CfgVehicles" >> _vehType >> "RenderTargets";
            if (isClass _rtRoot) then {
                {
                    private _rtCfg = _x;
                    private _clsName = toLower (configName _rtCfg);
                    private _rtName = toLower (getText (_rtCfg >> "renderTarget"));
                    private _isMirror = (_clsName find "mirror") >= 0
                        || {(_clsName find "zrcat") >= 0}
                        || {(_rtName find "mirror") >= 0}
                        || {(_rtName find "zrcat") >= 0};
                    if (!_isMirror) then {
                        {
                            private _pos = toLower (getText (_x >> "pointPosition"));
                            private _dir = toLower (getText (_x >> "pointDirection"));
                            if ((_pos find "mirror") >= 0
                                || {(_pos find "zrcat") >= 0}
                                || {(_dir find "mirror") >= 0}
                                || {(_dir find "zrcat") >= 0}) exitWith {
                                _isMirror = true;
                            };
                        } forEach ("true" configClasses _rtCfg);
                    };
                    if (_isMirror && {_rtName isNotEqualTo ""} && {!(_rtName in _targets)}) then {
                        _targets pushBack _rtName;
                    };
                } forEach ("true" configClasses _rtRoot);
            };
            _mirrorCsv = _targets joinString ",";
            DFOV_mirrorCache set [_vehType, _mirrorCsv];
        };
    };
    "dynamic_fov" callExtension ["set_mirrors", [_mirrorCsv]];
};

// Vehicle kind for PiP FOV overrides: 0 = none/infantry/FFV ADS, 1 = ground/ship, 2 = air.
private _vehKind = 0;
if (!_bypass && {!_inUav} && {_veh isNotEqualTo _unit} && {!(_isPersonTurret && {_inOptics})}) then {
    if (_veh isKindOf "Air") then {
        _vehKind = 2;
    } else {
        if (_veh isKindOf "LandVehicle" || {_veh isKindOf "Ship"}) then {
            _vehKind = 1;
        };
    };
};

private _baseFov = missionNamespace getVariable ["DFOV_hFov", 90];
private _profileFov = _baseFov;

if (_inUav) then {
    if (!(missionNamespace getVariable ["DFOV_useBaseUav", false])) then {
        _profileFov = missionNamespace getVariable ["DFOV_hFovUav", 90];
    };
} else {
    if (!_inOptics && {_isExternal}) then {
        if (!(missionNamespace getVariable ["DFOV_useBase3pp", false])) then {
            _profileFov = missionNamespace getVariable ["DFOV_hFov3pp", 90];
        };
    } else {
        if (_veh isNotEqualTo _unit) then {
            if (_veh isKindOf "Air") then {
                if (!(missionNamespace getVariable ["DFOV_useBaseAir", false])) then {
                    _profileFov = missionNamespace getVariable ["DFOV_hFovAir", 105];
                };
            } else {
                if (_veh isKindOf "LandVehicle" || {_veh isKindOf "Ship"}) then {
                    if (!(missionNamespace getVariable ["DFOV_useBaseGround", false])) then {
                        _profileFov = missionNamespace getVariable ["DFOV_hFovGround", 95];
                    };
                };
            };
        };
    };
};

// Mode detection: 0 = HIPFIRE, 1 = ADS_3D (iron sights / non-magnifying 1x sights), 2 = ADS_2D (0ms vanilla snap).
// Strict rule: vehicle/UAV optics always snap to ADS_2D; infantry optics with useModelOptics == 1 OR opticsZoomInit < 0.35 snap to ADS_2D.
private _mode = 0;
if (!_bypass && {_inOptics}) then {
    if (_inUav || {(_veh isNotEqualTo _unit) && {!_isPersonTurret}}) then {
        _mode = 2;
    } else {
        private _weapon = currentWeapon _unit;
        if (_weapon isEqualTo "") then {
            DFOV_isAds = false;
        } else {
            if (cameraView isEqualTo "GUNNER") then {
                private _use2D = false;
                private _liveFov = getObjectFOV _cam;
                private _optic = "";
                if (_weapon isEqualTo (primaryWeapon _unit)) then {
                    _optic = (primaryWeaponItems _unit) param [2, ""];
                } else {
                    if (_weapon isEqualTo (secondaryWeapon _unit)) then {
                        _optic = (secondaryWeaponItems _unit) param [2, ""];
                    } else {
                        if (_weapon isEqualTo (handgunWeapon _unit)) then {
                            _optic = (handgunItems _unit) param [2, ""];
                        };
                    };
                };

                private _opticsModesCfg = configNull;
                if (_optic isNotEqualTo "") then {
                    _opticsModesCfg = configFile >> "CfgWeapons" >> _optic >> "ItemInfo" >> "OpticsModes";
                };
                if (!isClass _opticsModesCfg) then {
                    _opticsModesCfg = configFile >> "CfgWeapons" >> _weapon >> "OpticsModes";
                };

                if (isClass _opticsModesCfg) then {
                    private _modes = "true" configClasses _opticsModesCfg;
                    if (count _modes > 0) then {
                        private _active = configNull;
                        private _modeKey = _unit getOpticsMode 0;
                        if (_modeKey isEqualType "" && {_modeKey isNotEqualTo ""}) then {
                            private _cand = _opticsModesCfg >> _modeKey;
                            if (isClass _cand) then {
                                _active = _cand;
                            };
                        } else {
                            if (_modeKey isEqualType 0 && {_modeKey >= 0} && {_modeKey < count _modes}) then {
                                _active = _modes select _modeKey;
                            };
                        };

                        if (isNull _active) then {
                            if (count _modes isEqualTo 1) then {
                                _active = _modes select 0;
                            } else {
                                private _bestDiff = 1e9;
                                _active = _modes select 0;
                                {
                                    private _zoomInit = getNumber (_x >> "opticsZoomInit");
                                    private _zoomMax = getNumber (_x >> "opticsZoomMax");
                                    private _ref = if (_zoomInit > 0) then { _zoomInit } else { _zoomMax };
                                    if (_ref > 0) then {
                                        private _diff = abs (_liveFov - _ref);
                                        if (_diff < _bestDiff) then {
                                            _bestDiff = _diff;
                                            _active = _x;
                                        };
                                    };
                                } forEach _modes;
                            };
                        };

                        private _useModel = getNumber (_active >> "useModelOptics");
                        private _zoomInit = getNumber (_active >> "opticsZoomInit");
                        if (_useModel isEqualTo 1 || {_zoomInit > 0 && {_zoomInit < 0.35}}) then {
                            _use2D = true;
                        };
                    };
                } else {
                    private _wepCfg = configFile >> "CfgWeapons" >> _weapon;
                    private _wepOptModel = getText (_wepCfg >> "modelOptics");
                    private _wepZoomInit = getNumber (_wepCfg >> "opticsZoomInit");
                    if ((_wepOptModel isNotEqualTo "" && {_wepOptModel isNotEqualTo "-"} && {_wepOptModel isNotEqualTo "\A3\weapons_f\reticle\optics_empty"})
                        || {_wepZoomInit > 0 && {_wepZoomInit < 0.35}}
                        || {_wepZoomInit <= 0 && {_liveFov > 0} && {_liveFov < 0.35}}) then {
                        _use2D = true;
                    };
                };

                _mode = if (_use2D) then { 2 } else { 1 };
            };
        };
    };
};

// Debounce ZoomTemp in hipfire so a brief RMB click to enter ADS does not cause pre-ADS zoom jitter.
if ((inputAction "zoomTemp") > 0) then {
    if (DFOV_zoomTempSince < 0) then {
        DFOV_zoomTempSince = diag_tickTime;
    };
} else {
    DFOV_zoomTempSince = -1;
};

private _zoomTemp = false;
if (_mode isEqualTo 0) then {
    _zoomTemp = (DFOV_zoomTempSince >= 0) && {(diag_tickTime - DFOV_zoomTempSince) >= 0.12};
} else {
    if (_mode isEqualTo 1) then {
        _zoomTemp = DFOV_zoomTempSince >= 0;
    };
};

// Dynamic opt-in offsets (applied only while in hipfire/cockpit, never in ADS or bypass).
private _dynOffset = 0;
if (!_bypass && {_mode isEqualTo 0}) then {
    private _sprintKick = missionNamespace getVariable ["DFOV_sprintKick", 0];
    if (_sprintKick > 0) then {
        if (_veh isEqualTo _unit) then {
            private _spd = speed _unit;
            if (_spd > 15 || {((animationState _unit) find "meva") >= 0 && {_spd > 8}}) then {
                _dynOffset = _dynOffset + _sprintKick;
            };
        } else {
            if (_veh isKindOf "LandVehicle") then {
                private _spd = abs (speed _veh);
                if (_spd > 30) then {
                    private _factor = ((_spd - 30) / 70) min 1;
                    _dynOffset = _dynOffset + (_sprintKick * _factor);
                };
            };
        };
    };

    private _freelookBoost = missionNamespace getVariable ["DFOV_freelookBoost", 0];
    if (_freelookBoost > 0 && {freeLook || {(inputAction "lookAround") > 0}}) then {
        _dynOffset = _dynOffset + _freelookBoost;
    };
};

// Quantize dynamic offset to 0.25 deg steps to avoid redundant callExtension traffic.
_dynOffset = (round (_dynOffset * 4)) / 4;

private _state = [_mode, _profileFov, _dynOffset, _zoomTemp, _bypass, _vehKind];
if (_state isNotEqualTo DFOV_lastState) then {
    DFOV_lastState = _state;
    _state call DFOV_fnc_syncState;
};
