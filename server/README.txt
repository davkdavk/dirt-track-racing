DIRT TRACK SERVER

For Dirt Track Racing, Dirt Track Racing 2 and Leadfoot, on an Orange Pi or any
other Linux machine that stays on. Xbox 360s and Wiis race in the same rooms.
It can run beside the Powerslide server: the ports are different.

INSTALL

1. Copy this folder to the Orange Pi.
2. In a terminal there, inside the folder:
       sudo sh install.sh
3. It prints the server's address and a page that shows who is on.
   It now starts by itself whenever the Orange Pi does.

To update, do the same again with the new folder. Your settings stay.

PLAY AT HOME

Pick MULTIPLAYER. It finds the server by itself and shows the rooms of the game
that you have open. Pick the room, then I AM READY. You race against 9 computer
cars, also when nobody else is there. The race starts 5 seconds after everybody
is ready, or 20 seconds after the first one is.
Or open a room of your own to choose the track and the computer cars. There you
need at least one more player.

The computer cars run on the console of the player who has been in the room the
longest. If that player leaves in the middle of a race, it is over and everybody
is back in the room. There are 16 places.

PLAY FROM OUTSIDE YOUR HOME

Forward these on your router to the Orange Pi:
       TCP 8810
       UDP 8810
       UDP 8710
Your friends type your internet address in SERVER on the same screen.
On your own network, keep using the server's home address.
Leave port 8090 closed: it is only the page that shows who is on.

SEND A PLAYER AWAY

       sudo dirttrack                   who is on, and who is blocked
       sudo dirttrack kick NAME         out for ten minutes
       sudo dirttrack block NAME        out for good (an address works too)
       sudo dirttrack unblock NAME      may come in again
It goes by internet address, so everybody in the same home is out as well.

SETTINGS

/opt/dirttrack-server/server.ini has the tracks, laps, computer cars and so on.
After a change:       sudo systemctl restart dirttrack
What it is doing:     sudo journalctl -u dirttrack -f
Remove it:            sudo sh install.sh remove
