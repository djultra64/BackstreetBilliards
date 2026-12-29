// Backstreet Billiards PC port by djultra64.
#include "language.hpp"
#include "music_screen.hpp"

#include <imgui.h>

#include <algorithm>
#include <utility>

namespace billiards::port {
using i18n::tr;
using input::actionBit;

void MusicScreen::Cursor::keepVisible(int count) {
    index = std::clamp(index,0,std::max(0,count-1));
    first = std::clamp(first,std::max(0,index-visibleRows+1),index);
    first = std::min(first,std::max(0,count-visibleRows));
}

void MusicScreen::Cursor::move(int delta,int count,bool wrap) {
    index += delta;
    if (wrap && count>0) index = (index+count)%count;
    keepVisible(count);
}

int MusicScreen::count(const Music& m) const {
    return int(queue() ? m.playlist().size() : m.entries().size());
}

void MusicScreen::enter(Mask down) {
    // Do not turn the button that opened Music into a second press.
    held = blocked = down;
    pressed = repeatKey = 0;
    popup = Popup::None;
    closing = false;
    focusTime = ImGui::GetTime();
}

void MusicScreen::observe(Mask down) {
    blocked &= down;
    pressed |= down & ~held & ~blocked;
    held = down;
}

void MusicScreen::update(Music& m) {
    m.update();
    const double now = ImGui::GetTime();
    if (revision!=m.revision()) {
        revision = m.revision();
        if (restore && restore->directory==m.directory()) {
            files = restore->cursor;
            focusedFile = restore->file;
        } else if (opening) {
            files = {};
            focusedFile.clear();
        }
        opening = false;
        restore.reset();
        // Look up the actual file after a refresh, not just its old index.
        const auto& entries = m.entries();
        if (!focusedFile.empty()) {
            const auto it = std::find_if(entries.begin(),entries.end(),
                [&](const auto& item) { return item.path==focusedFile; });
            if (it!=entries.end()) files.index = int(it-entries.begin());
        }
        files.keepVisible(int(entries.size()));
        focusTime = now;
    }
    if (!m.entries().empty()) focusedFile = m.entries()[files.index].path;
    tracks.keepVisible(int(m.playlist().size()));
    if (!m.message().empty()) {
        message = m.message();
        m.dismissMessage();
        messageUntil = now+3.0;
    }
    if (now>messageUntil) message.clear();
}

void MusicScreen::navigate(Music& m,const Path& to) {
    if (m.busy() || to==m.directory()) return;
    history.push_back({m.directory(),focusedFile,files});
    opening = true;
    m.open(to);
}

void MusicScreen::previousFolder(Music& m) {
    if (history.empty()) return;
    restore = std::move(history.back());
    history.pop_back();
    opening = true;
    m.open(restore->directory);
}

void MusicScreen::changeTab(Music& m,Tab next) {
    if (next==tab) return;
    tab = next;
    cursor().keepVisible(count(m));
    message.clear();
    focusTime = ImGui::GetTime();
}

void MusicScreen::move(Music& m,int delta,bool wrap) {
    if (popup!=Popup::None) {
        const int n = popup==Popup::Options ? int(options.size()) : 2;
        choice = wrap ? (choice+delta+n)%n : std::clamp(choice+delta,0,n-1);
    } else if (tab==Tab::Speaker) {
        servers.move(delta,int(remote.servers.size()),wrap);
        focusTime = ImGui::GetTime();
    } else if (queue() || !m.busy()) {
        cursor().move(delta,count(m),wrap);
        if (!queue() && !m.entries().empty()) focusedFile = m.entries()[files.index].path;
        focusTime = ImGui::GetTime();
    }
}

const char* MusicScreen::optionName(Option option) const {
    switch (option) {
    case Option::Locations: return tr("Locations");
    case Option::Parent: return tr("Up One Folder");
    case Option::Add: return tr("Add This Folder");
    case Option::Refresh: return tr("Refresh");
    case Option::Stop: return tr("Stop Music");
    case Option::Clear: return tr("Clear Playlist");
    case Option::Exit: return tr("Back to Pause");
    case Option::ChooseServer: return tr("Choose Server");
    case Option::Forget: return tr("Forget Pairing");
    case Option::TurnOff: return tr("Turn Off");
    }
    return "";
}

void MusicScreen::openOptions(const Music& m) {
    options.clear();
    if (tab==Tab::Speaker) {
        if (remote.state!=Speaker::State::Off) {
            options.push_back(Option::ChooseServer);
            options.push_back(Option::Forget);
            options.push_back(Option::TurnOff);
        }
    } else {
        if (!m.directory().empty()) {
            options.push_back(Option::Locations);
            if (!queue()) {
                options.push_back(Option::Parent);
                options.push_back(Option::Add);
            }
        }
        if (!queue()) options.push_back(Option::Refresh);
        if (!m.playlist().empty()) {
            options.push_back(Option::Stop);
            options.push_back(Option::Clear);
        }
    }
    options.push_back(Option::Exit);
    popup = Popup::Options;
    choice = 0;
}

void MusicScreen::choose(Music& m) {
    const auto mode = std::exchange(popup,Popup::None);
    if (mode==Popup::Clear) {
        if (!choice) {
            m.clear();
            tracks = {};
        }
    } else if (mode==Popup::Forget) {
        if (!choice) speaker->forgetPairing();
    } else if (mode==Popup::AddFolder) {
        if (!choice) m.addFolder(folderToAdd);
    } else if (mode==Popup::Options) {
        switch (options[choice]) {
        case Option::Locations: changeTab(m,Tab::Files); navigate(m,{}); break;
        case Option::Parent: {
            const auto parent = m.directory().parent_path();
            navigate(m,parent==m.directory() ? Path{} : parent);
            break;
        }
        case Option::Add:
            folderToAdd = m.directory();
            popup = Popup::AddFolder;
            choice = 0;
            break;
        case Option::Refresh: m.refresh(); break;
        case Option::Stop: m.stop(); break;
        case Option::Clear: popup = Popup::Clear; choice = 1; break;
        case Option::Exit: closing = true; break;
        case Option::ChooseServer: speaker->chooseServer(); servers = {}; break;
        case Option::Forget: popup = Popup::Forget; choice = 1; break;
        case Option::TurnOff: speaker->setEnabled(false); break;
        }
    } else if (tab==Tab::Speaker) {
        speakerConfirm();
    } else if (queue()) {
        if (m.playlist().empty()) changeTab(m,Tab::Files);
        else m.play(tracks.index);
    } else if (!m.busy() && !m.entries().empty()) {
        const auto& entry = m.entries()[files.index];
        if (entry.folder) navigate(m,entry.path);
        else m.add(entry.path,true);
    }
}

const char* MusicScreen::speakerConfirmLabel() const {
    using State = Speaker::State;
    switch (remote.state) {
    case State::Off: return tr("Turn on");
    case State::Choosing: return tr("Connect");
    case State::PairingRequest: return tr("Show pairing code");
    case State::Error: return tr("Try again");
    case State::Ready:
    case State::Paused: return tr("Play");
    case State::Playing: return tr("Pause");
    default: return nullptr;
    }
}

void MusicScreen::speakerConfirm() {
    using State = Speaker::State;
    switch (remote.state) {
    case State::Off: speaker->setEnabled(true); break;
    case State::Choosing:
        servers.keepVisible(int(remote.servers.size()));
        speaker->useServer(std::size_t(servers.index));
        break;
    case State::PairingRequest: speaker->allowPairing(); break;
    case State::Error: speaker->retry(); break;
    case State::Ready:
    case State::Paused:
    case State::Playing: speaker->playPause(); break;
    default: break;
    }
}

void MusicScreen::extra(Music& m) {
    if (queue()) {
        if (!m.playlist().empty()) m.stop();
    } else if (!m.busy() && !m.entries().empty()) {
        const auto& item = m.entries()[files.index];
        if (item.folder) {
            folderToAdd = item.path;
            popup = Popup::AddFolder;
            choice = 0;
        } else if (m.queued(item.path)) {
            const auto& list = m.playlist();
            const auto it = std::find(list.begin(),list.end(),item.path.lexically_normal());
            if (it!=list.end()) tracks.index = int(it-list.begin());
            changeTab(m,Tab::Playlist);
        } else {
            m.add(item.path,false);
        }
    }
}

void MusicScreen::cancel(Music& m) {
    if (popup!=Popup::None) {
        popup = Popup::None;
    } else if (tab!=Tab::Speaker && m.busy()) {
        m.cancelScan();
        if (restore) history.push_back(std::move(*restore));
        else if (opening && !history.empty()) history.pop_back();
        opening = false;
        restore.reset();
    } else if (tab==Tab::Files && !history.empty()) {
        previousFolder(m);
    } else {
        closing = true;
    }
}

void MusicScreen::command(Music& m,Action action,bool repeated) {
    if (action==goBack) cancel(m);
    else if (action==Action::Up || action==Action::Down)
        move(m,action==Action::Up ? -1 : 1,!repeated);
    else if (action==openOrPlay) choose(m);
    else if (popup!=Popup::None) {
        if (action==more) popup = Popup::None;
    } else if (action==exitMusic) closing = true;
    else if (action==prevView || action==nextView)
        changeTab(m,Tab((int(tab)+(action==prevView ? 2 : 1))%3));
    else if (tab==Tab::Speaker) {
        const bool listening = remote.state==Speaker::State::Ready
                            || remote.state==Speaker::State::Paused
                            || remote.state==Speaker::State::Playing;
        if (action==more) openOptions(m);
        else if (action==Action::Left || action==Action::Right)
            speaker->setVolume(remote.volume+(action==Action::Left ? -5 : 5));
        else if (action==playPause && listening) speaker->playPause();
        else if (action==prevTrack && listening) speaker->previous();
        else if (action==nextTrack && listening) speaker->next();
    } else if (action==more && !m.busy()) openOptions(m);
    else if (action==addOrStop) extra(m);
    else if (action==Action::Left || action==Action::Right)
        m.setVolume(m.volume()+(action==Action::Left ? -5 : 5));
    else if (action==playPause) m.toggle();
    else if (action==prevTrack || action==nextTrack) m.skip(action==prevTrack ? -1 : 1);
}
} // namespace billiards::port
