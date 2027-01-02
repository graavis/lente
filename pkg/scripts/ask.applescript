-- Removes the older copies of Lente it is given, with an administrator's password.
on run old
	set c to "/bin/rm -rf"
	repeat with f in old
		set c to c & " " & quoted form of (contents of f)
	end repeat
	try
		do shell script c with prompt "An older Lente is installed for everyone on this Mac. The installer wants to remove it, so that only the new one is left." with administrator privileges
	on error
		display dialog "The new Lente is installed, but an older one is still in the Library folder of this Mac, and music apps may open that one. To remove it, run this installer again." with title "Lente" buttons {"OK"} default button 1 with icon caution giving up after 120
	end try
end run
