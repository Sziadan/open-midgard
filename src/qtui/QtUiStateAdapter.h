#pragma once

#include <memory>
#include <QString>
#include <QVariantMap>
#include "core/GuildState.h"

struct QtUiRowCache;
class CGameMode;
class QObject;
class QtUiState;
enum class RenderBackendType;

class QtUiStateAdapter {
public:
    QtUiStateAdapter();
    ~QtUiStateAdapter();

    QObject* stateObject() const;
    void setLastInput(const QString& value);
    void syncChat();
    void syncMessenger();
    void syncMinimap();
    bool syncMenu(RenderBackendType activeBackend,
        RenderBackendType nativeOverlayBackend);
    bool syncGameplay(CGameMode& mode,
        RenderBackendType activeBackend,
        RenderBackendType nativeOverlayBackend,
        int mouseX,
        int mouseY);

private:
    std::unique_ptr<QtUiRowCache> m_rows;
    QtUiState* m_state;
};

// Adds protocol-backed member presence and appearance fields to the row consumed by RoGuild.qml.
void PopulateGuildMemberPresenceData(QVariantMap& row,const ro::guild::Member& member);
