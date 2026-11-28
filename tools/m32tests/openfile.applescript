-- openfile.applescript <process name> <menu path "File/Open…"> <POSIX path>: choose a file in the app's Open panel
-- the way a person would (Cmd-Shift-G, type the path, Return, Return). Stops if the app is not frontmost.
on run argv
	set pn to item 1 of argv
	set thePath to item 3 of argv
	tell application "System Events"
		tell process pn
			set frontmost to true
			delay 1
			if not frontmost then return "not frontmost"
			click menu item "Open…" of menu "File" of menu bar 1
			delay 2
			if not frontmost then return "not frontmost after menu"
			keystroke "g" using {command down, shift down}
			delay 1
			keystroke thePath
			delay 1
			key code 36
			delay 1
			if not frontmost then return "not frontmost before open"
			key code 36
		end tell
	end tell
	return "done"
end run
