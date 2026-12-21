class CfgPatches {
    class fov_core {
        name = "Dynamic FOV Core";
        author = "Dynamic FOV Team";
        units[] = {};
        weapons[] = {};
        requiredVersion = 2.10;
        requiredAddons[] = {"CBA_Main"};
        version = "1.0.0";
        versionStr = "1.0.0";
        versionAr[] = {1, 0, 0};
    };
};

class Extended_PreInit_EventHandlers {
    class fov_core {
        init = "call compile preprocessFileLineNumbers '\fov_core\XEH_preInit.sqf'";
    };
};

class Extended_PostInit_EventHandlers {
    class fov_core {
        init = "call compile preprocessFileLineNumbers '\fov_core\XEH_postInit.sqf'";
    };
};

class CfgFunctions {
    class DFOV {
        class Core {
            file = "\fov_core\functions";
            class init {};
            class pushConfig {};
            class onOptics {};
            class syncState {};
            class evaluateState {};
            class showToast {};
        };
    };
};
