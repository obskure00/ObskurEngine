EXTERNAL flag(key)
EXTERNAL set_flag(key, value)
EXTERNAL start_quest(id)
EXTERNAL give_item(id, count)
EXTERNAL has_item(id, count)
EXTERNAL take_item(id, count)

=== rill ===
{ flag("chapel.delivered"):
    I will carry the register from here. #speaker:rill
    -> END
}
{ flag("chapel.returned"):
    { flag("chapel.mercy"):
        You put my brother's name back. I heard him singing all the way here. #speaker:rill
    - else:
        The Warden fell. This seal is all I have left of my brother. #speaker:rill
    }
    -> return_seal
}
{ flag("chapel.page"):
    { flag("chapel.free"):
        Take the east door out of the crypt. The cloister brings you home. #speaker:rill
    - else:
        Follow the lamps east. The Scribe keeps the book in the chapel. #speaker:rill
    }
    -> END
}
My brother rang the flood bell until the river took him. They tore his page from the book. #speaker:rill
* [Carry the missing page.]
    ~ start_quest("register")
    ~ set_flag("chapel.page", true)
    ~ give_item("gold", 5)
    Take it east to the Scribe. Here are five coins if you want a burial ribbon from Nell by the chapel door. #speaker:rill
    -> END
* [Leave it here.]
    I can wait. #speaker:rill
    -> END

=== scribe ===
{ not flag("chapel.page"):
    Rill has the last page. Go west and ask for it. #speaker:scribe
    -> END
}
{ flag("chapel.free"):
    Return through the cloister east of the crypt. #speaker:scribe
    -> END
}
{ flag("chapel.chosen"):
    { flag("chapel.mercy"):
        Read the page at the little blue bell in the crypt. #speaker:scribe
    - else:
        The Warden will fight you in the crypt. #speaker:scribe
    }
    -> END
}
The Warden swore to guard an empty book. The names will release it. A blade can break the oath too. #speaker:scribe
* [Restore the names.]
    ~ set_flag("chapel.mercy", true)
    ~ set_flag("chapel.chosen", true)
    Go east. Read the page at the blue bell. #speaker:scribe
    -> END
* [Challenge the Warden.]
    ~ set_flag("chapel.challenge", true)
    ~ set_flag("chapel.chosen", true)
    Go east. Watch the ground before the bell strikes. #speaker:scribe
    -> END

=== return_seal ===
* [Accept the seal.]
    { has_item("ribbon", 1):
        ~ take_item("ribbon", 1)
        ~ set_flag("chapel.ribbon", true)
        I will tie Nell's ribbon to the bell rope. Let the river see it too. #speaker:rill
    }
    { flag("chapel.mercy"):
        -> names_restored
    - else:
        -> oath_broken
    }

=== names_restored ===
~ set_flag("chapel.names_restored", true)
The Names Restored. Every year at flood tide, the Warden reads the names aloud. #speaker:rill
-> roll_credits

=== oath_broken ===
~ set_flag("chapel.oath_broken", true)
The Broken Oath. The bell has gone quiet. I will read the names myself. #speaker:rill
-> roll_credits

=== roll_credits ===
* [Finish the journey.]
    ~ set_flag("chapel.delivered", true)
    -> END
