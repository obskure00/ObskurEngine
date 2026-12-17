EXTERNAL start_quest(id)

VAR quest__crypt__stage = 0

-> mira

=== mira ===
{ quest__crypt__stage:
- 0: Will you silence the bell? #speaker:mira
    -> offer
- 1: Find the key and clear out the slimes. #speaker:mira
- 2: You found it! Tell me everything. #speaker:mira
- else: Thank you, hero. #speaker:mira
}
-> END

=== offer ===
* [I will.]
    ~ start_quest("crypt")
    Take the key and pull the lever. #speaker:mira
    -> END
* [How do I get there?]
    Follow the road east past Oda. #speaker:mira
    -> offer
