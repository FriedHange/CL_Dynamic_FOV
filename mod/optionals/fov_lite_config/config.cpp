class CfgPatches {
    class fov_lite_config {
        name = "Dynamic FOV Lite (Config Only)";
        author = "Dynamic FOV Team";
        units[] = {};
        weapons[] = {};
        requiredVersion = 2.00;
        requiredAddons[] = {
            "A3_Characters_F",
            "A3_Data_F",
            "A3_Soft_F",
            "A3_Air_F",
            "A3_Boat_F"
        };
        version = "1.0.0";
        versionStr = "1.0.0";
        versionAr[] = {1, 0, 0};
    };
};

class CfgVehicles {
    class Man;
    class CAManBase: Man {
        class ViewPilot {
            initFov = 0.90;
            minFov = 0.25;
            maxFov = 1.25;
        };
    };

    class LandVehicle;
    class Car: LandVehicle {
        class ViewPilot {
            initFov = 0.90;
            minFov = 0.25;
            maxFov = 1.25;
        };
    };

    class Tank: LandVehicle {
        class ViewPilot {
            initFov = 0.90;
            minFov = 0.25;
            maxFov = 1.25;
        };
    };

    class Air;
    class Helicopter: Air {
        class ViewPilot {
            initFov = 0.90;
            minFov = 0.25;
            maxFov = 1.25;
        };
    };

    class Plane: Air {
        class ViewPilot {
            initFov = 0.90;
            minFov = 0.25;
            maxFov = 1.25;
        };
    };

    class AllVehicles;
    class Ship: AllVehicles {
        class ViewPilot {
            initFov = 0.90;
            minFov = 0.25;
            maxFov = 1.25;
        };
    };
};
