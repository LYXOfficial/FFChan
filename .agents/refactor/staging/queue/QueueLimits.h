// Bounded budgets shared by the task-queue translation units.
//
// History is a convenience log, not a database: bound both the number of rows
// and the total log bytes so a long session cannot grow it without limit.
#pragma once

namespace FFChan {

constexpr int kMaxHistoryTasks = 200;
constexpr int kMaxHistoryLogBytes = 2 * 1024 * 1024;
constexpr int kMaxTaskLogBytes = 8192;

} // namespace FFChan
