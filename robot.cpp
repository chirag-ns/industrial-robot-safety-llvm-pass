#include <iostream>
using namespace std;

// Emergency stop function
extern "C" __attribute__((noinline))
void emergency_stop_check()
{
    cout << "Emergency stop check performed!" << endl;
}

// Robot movement function
extern "C" __attribute__((noinline))
void motor_command()
{
    cout << "Robot motor activated." << endl;
}

// Base class
class Robot
{
public:
    virtual void robotStatus()
    {
        cout << "Robot is operational." << endl;
    }
};

// Derived class
class IndustrialRobot : public Robot
{
public:

    void moveRobotSafely()
    {
        cout << "Safe robot movement." << endl;
        emergency_stop_check();
        motor_command();
    }

    void moveRobotUnsafe()
    {
        cout << "Robot movement without safety check." << endl;
        motor_command();
    }

    void robotStatus() override
    {
        cout << "Industrial robot is active." << endl;
    }
};

int main()
{
    IndustrialRobot robot;

    robot.robotStatus();

    robot.moveRobotSafely();
    robot.moveRobotUnsafe();

    return 0;
}
