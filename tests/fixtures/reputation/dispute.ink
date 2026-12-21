EXTERNAL standing(faction)
EXTERNAL change_standing(faction, amount)
EXTERNAL flag(key)

=== pay ===
~ change_standing("guild", 10)
The ferrymen received their wages. Standing {standing("guild")}.
-> END

=== seize ===
~ change_standing("guild", -20)
We will take the case to the council. Standing {standing("guild")}.
-> END

=== repay ===
~ change_standing("guild", 30)
The council accepted repayment. Standing {standing("guild")}.
-> END

=== report ===
{flag("modules.reputation.met.endorsed"):
    The ferry is yours.
- else:
    Settle the wages first.
}
-> END
