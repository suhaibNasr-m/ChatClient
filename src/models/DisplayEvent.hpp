#pragma once

#include <QString>

namespace chatclient {

enum class DisplayKind {
    Chat,
    Join,
    Leave,
    System,
};

struct DisplayEvent {
    QString author;
    QString body;
    QString timestamp;  // Local HH:mm:ss for display; not persisted.
    bool isOwn{false};
    DisplayKind kind{DisplayKind::System};
};

}  // namespace chatclient