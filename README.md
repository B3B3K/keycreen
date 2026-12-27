# Joystick Controller

This is a GTK+ 3-based application that allows controlling an on-screen virtual keyboard with mause

## Dependencies
To compile and run the program, you need the following libraries:
- **GTK+ 3**: For the graphical user interface (on-screen keyboard).
- **libevdev**: For reading joystick input events.
- **pthread**: For multithreading support.
- **Linux input subsystem**: For simulating mouse and keyboard events via `/dev/uinput`.

On Debian-based systems (e.g., Ubuntu), install the dependencies with:
```bash
sudo apt-get update
sudo apt-get install libgtk-3-dev libevdev-dev

g++ -o joystick_controller joystick_controller.cpp $(pkg-config --cflags --libs gtk+-3.0 libevdev) -pthread
