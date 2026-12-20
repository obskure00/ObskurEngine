#include "core/local_file.hpp"
#include "core/log.hpp"
#include "sim/assets/vfs.hpp"
#include "sim/data/record_db.hpp"

#include "sim/data/record_save.hpp"
#include <fstream>

namespace obskur::data {
namespace fs = std::filesystem;
bool detail::RecordEdit::matches() const {
    bool missing = false;
    auto found = readLocalText(live, &missing);
    return original ? found && *found == *original : missing;
}

namespace {
using Edit = detail::RecordEdit;
// A publication cannot replace a file another writer created in the gap.
// Keep displaced files available until the entire batch has succeeded.
bool publish(Edit& edit) {
    std::error_code ec;
    if (!edit.matches()) return false;
    if (edit.original) {
        if (!fs::equivalent(edit.live, edit.backup, ec) || !fs::remove(edit.live, ec)) return false;
        edit.displaced = true;
        if (readLocalText(edit.backup) != *edit.original) return false;
    }
    fs::create_hard_link(edit.candidate, edit.live, ec);
    if (ec) return false;
    edit.installed = true;
    return readLocalText(edit.live) == edit.bytes;
}

bool restore(const Edit& edit) {
    std::error_code ec;
    if (edit.installed) {
        if (!fs::equivalent(edit.live, edit.candidate, ec) ||
            readLocalText(edit.live) != edit.bytes)
            return false;
        if (!fs::remove(edit.live, ec)) return false;
    }
    if (edit.displaced) {
        fs::create_hard_link(edit.backup, edit.live, ec);
        if (ec) return false;
    }
    return true;
}

bool safeDestination(const fs::path& root, const std::string& file) {
    if (root.empty() || assets::normalizePath(file) != file || file.find('\0') != std::string::npos)
        return false;
    auto path = root;
    for (const auto& part : fs::path(file)) {
        path /= part;
        std::error_code ec;
        if (fs::is_symlink(fs::symlink_status(path, ec))) return false;
        if (ec && ec != std::errc::no_such_file_or_directory) return false;
    }
    return true;
}
} // namespace

detail::Publication detail::publishBatch(std::span<RecordEdit> batch, std::string& failedFile) {
    for (auto& edit : batch) {
        if (publish(edit)) continue;
        failedFile = edit.file;
        bool restored = true;
        for (auto it = batch.rbegin(); it != batch.rend(); ++it)
            restored = restore(*it) && restored;
        return restored ? Publication::RolledBack : Publication::Recover;
    }
    return Publication::Complete;
}

bool RecordDb::current(std::string* error) const {
    // All documents participate in dependency analysis. External changes in
    // an untouched document can also introduce dangling references.
    auto changed = [&](const std::string& file) {
        if (error) *error = "Record files changed. Reopen before editing: " + file;
        return false;
    };
    for (const auto& [file, bytes] : originals_)
        if (vfs_->readText(file) != bytes) return changed(file);
    for (const auto& info : types_)
        for (const auto& file : vfs_->list("data/" + info.folder, ".json"))
            if (!originals_.contains(file)) return changed(file);
    return true;
}

std::vector<std::string> RecordDb::save(std::string* error) {
    auto reject = [&](std::string why) {
        if (error) *error = why;
        log::error("database: {}", why);
        return std::vector<std::string>{};
    };
    if (dirty_.empty()) return {};
    std::string failure;
    if (!current(&failure)) return reject(failure);
    if (!validate().empty()) return reject(issues_.front().text());
    std::error_code ec;
    const auto pending = writeRoot_ / ".obskur-records-pending";
    std::vector<Edit> batch;
    for (const auto& file : dirty_) {
        if (!safeDestination(writeRoot_, file)) return reject("Invalid project path " + file);
        auto it = originals_.find(file);
        auto& next = batch.emplace_back(Edit{file, fileText(file), writeRoot_ / file,
                                             pending / "after" / file, pending / "before" / file,
                                             it == originals_.end() ? nullptr : &it->second});
        auto real = vfs_->resolve(file);
        if (!next.matches() || (real && !fs::equivalent(*real, next.live, ec)))
            return reject("File changed or outside this project: " + file);
    }
    if (!fs::create_directory(pending, ec))
        return reject("Cannot start save. Check .obskur-records-pending for an interrupted batch.");
    auto cleanup = [&] {
        // Only remove files we created, never an unknown recovery directory.
        for (auto& edit : batch) {
            for (const auto& path : {edit.candidate, edit.backup}) {
                fs::remove(path, ec);
                for (auto dir = path.parent_path(); dir != pending && !dir.empty();
                     dir = dir.parent_path())
                    if (!fs::remove(dir, ec)) break;
            }
        }
        fs::remove(pending, ec);
    };
    for (auto& edit : batch) {
        for (const auto& path : {edit.live, edit.candidate, edit.backup}) {
            fs::create_directories(path.parent_path(), ec);
            if (ec) {
                cleanup();
                return reject("Cannot prepare " + edit.file);
            }
        }
        std::ofstream out(edit.candidate, std::ios::binary);
        out << edit.bytes;
        out.close();
        if (!out || readLocalText(edit.candidate) != edit.bytes) {
            cleanup();
            return reject("Cannot stage " + edit.file);
        }
        if (edit.original) {
            fs::create_hard_link(edit.live, edit.backup, ec);
            if (ec) {
                cleanup();
                return reject("Cannot back up " + edit.file + ". Saving requires hard links.");
            }
        }
    }
    auto result = detail::publishBatch(batch, failure);
    if (result != detail::Publication::Complete) {
        const bool restored = result == detail::Publication::RolledBack;
        if (restored) cleanup();
        return reject("Cannot publish " + failure +
                      (restored ? ". Edits remain open."
                                : ". Recover files from .obskur-records-pending before retrying."));
    }
    cleanup();
    std::vector<std::string> written;
    for (auto& edit : batch) {
        originals_[edit.file] = std::move(edit.bytes);
        written.push_back(edit.file);
    }
    dirty_.clear();
    last_.reset();
    previousDirty_.clear();
    records_->load(*vfs_);
    return written;
}
} // namespace obskur::data
