#pragma once

#include "sim/data/record_db.hpp"

namespace obskur::editor {
struct RecordPanel {
    std::string type, record, filter, newId, message;
    std::optional<data::RecordDb::Rename> preview;
    // Returns true if the database needs revalidation after the frame.
    bool drawRelationships(data::RecordDb* db);
};
} // namespace obskur::editor
