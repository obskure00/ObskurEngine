EXTERNAL flag(key)
EXTERNAL set_flag(key, value)
EXTERNAL has_item(id, count)
EXTERNAL take_item(id, count)
EXTERNAL start_quest(id)

=== nera ===
{ flag("reeds.done"):
    The road is safe. Oda kept a reed pin for you. #speaker:nera
    -> END
}
The slimes follow the scent of crushed reeds. I could lure them away with a potion. #speaker:nera
* [I'll fight a slime in the crypt.]
    ~ start_quest("reeds")
    One will do. Oda will have your pin when you return. #speaker:nera
    -> END
* [Offer a potion instead.]
    { has_item("potion", 1):
        ~ start_quest("reeds")
        ~ take_item("potion", 1)
        ~ set_flag("reeds.truce", true)
        I'll lay the trail. Claim your pin from Oda. #speaker:nera
    - else:
        Oda sells potions in the market. Bring me one. #speaker:nera
    }
    -> END
