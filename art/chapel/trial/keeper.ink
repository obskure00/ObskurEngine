EXTERNAL flag(key)
EXTERNAL set_flag(key, value)
EXTERNAL give_item(id, count)

=== keeper ===
{ flag("chapel.received"):
    Keep the GIFT_LABEL safe. Follow the west lamp back to the nave.
    -> END
}
Welcome to ROOM_LABEL. Will you carry a memory of this place?
* [Take the GIFT_LABEL.]
    { give_item("keepsake", 1):
        ~ set_flag("chapel.received", true)
        The GIFT_LABEL is yours. Follow the west lamp back to the nave.
    - else:
        Make space for the GIFT_LABEL, then come back.
    }
    -> END
* [Maybe another time.]
    I will keep it here.
    -> END
