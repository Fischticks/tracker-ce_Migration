#ifndef DISPLAYSTARTUP_H_
#define DISPLAYSTARTUP_H_

class Platform;

// Starts the display (and, on Tracker Mini, the battery splash) during platform bring-up.
// Passed to the platform as the application's start-display function.
void startDisplay(Platform* platform);

#endif /* DISPLAYSTARTUP_H_ */
