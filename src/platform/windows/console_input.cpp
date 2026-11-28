
#include "platform/console_input.h"
#include <conio.h>

bool pause_requested()
{
    if (!_kbhit())
    {
        return false;
    }

    int key = _getch();

    return key == 'S' || key == 's';
}
