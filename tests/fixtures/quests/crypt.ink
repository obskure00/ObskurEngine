// A test story for quests (roadmap M14.3): Mira's line follows the crypt quest's stage, which
// the quest tracker keeps in the world state as quest.crypt.stage.
EXTERNAL start_quest(id)

VAR quest__crypt__stage = 0

-> mira

=== mira ===
{ quest__crypt__stage:
- 0: Have you seen the crypt? #speaker:mira
    ~ start_quest("crypt")
- 1: Find the key and clear out the slimes. #speaker:mira
- 2: You found it! Tell me everything. #speaker:mira
- else: Thank you, hero. #speaker:mira
}
-> END
