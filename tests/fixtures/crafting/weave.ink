EXTERNAL gather(node)
EXTERNAL craft(recipe)

=== cut ===
{gather("west_bank"):
    You cut two reeds.
- else:
    Leave the reeds here.
}
-> END

=== pull ===
{gather("towpath"):
    You gathered flax.
- else:
    Leave the flax here.
}
-> END

=== work ===
{craft("weave"):
    You wove a basket.
- else:
    Check your supplies and bag space.
}
-> END
