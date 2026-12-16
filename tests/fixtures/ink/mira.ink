// A test story for the Ink runtime (roadmap M14.1): lines with tags, choices, globals bound to
// the world state (`quest__stage` is the world key quest.stage) and external functions.
EXTERNAL has_item(item)
EXTERNAL give_item(item, count)

VAR gold = 10
VAR quest__stage = 0
VAR met_mira = false
VAR mood = "calm"

-> town

=== town ===
Good morning, traveller. #speaker:mira #portrait:smile #id:town_mira_01
~ met_mira = true
{ quest__stage > 0: You came back! }
* [Ask about the crypt] -> crypt
* {gold >= 5} [Buy a potion (5 gold) #price:5]
    ~ gold = gold - 5
    ~ give_item("potion", 1)
    Here you are. #speaker:mira
    -> town
* [Leave] Farewell. #speaker:mira #auto
    -> END

= crypt
The crypt lies north. #speaker:mira
{ has_item("key"):
    You have the key already. #speaker:mira
    ~ quest__stage = 2
- else:
    Find the key first. #speaker:mira
    ~ quest__stage = 1
}
~ mood = "worried"
-> END

=== shop ===
The shop is closed. #speaker:mira
-> END
