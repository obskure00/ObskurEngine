#pragma once
#include "sim/data/record_db.hpp"

namespace obskur::rpg {
// Identify authored IDs in stock record fields. Keep gameplay grammars
// outside the generic database and never treat prose as a reference.
data::RecordDb::Grammar recordGrammar();
} // namespace obskur::rpg
