#include "RemoteServer.h"
#include "BinaryData.h"

namespace gigrig
{

namespace
{
    constexpr int maxConnections = RemoteServer::mostConnections;
    constexpr int maxBodyBytes = 512 * 1024;
    constexpr int activeWindowMs = 4000;        // the JSON is only kept fresh while a page asked for something this recently

    const char* typeFor (const juce::String& name)
    {
        if (name.endsWith (".html"))    return "text/html; charset=utf-8";
        if (name.endsWith (".js"))      return "application/javascript; charset=utf-8";
        if (name.endsWith (".css"))     return "text/css; charset=utf-8";
        if (name.endsWith (".json"))    return "application/json; charset=utf-8";
        if (name.endsWith (".svg"))     return "image/svg+xml";
        if (name.endsWith (".png"))     return "image/png";
        if (name.endsWith (".webmanifest")) return "application/manifest+json";
        return "text/plain; charset=utf-8";
    }

    RemoteServer::Response text (int status, const juce::String& type, const juce::String& body)
    {
        RemoteServer::Response r;
        r.status = status;
        r.type = type;
        r.body.append (body.toRawUTF8(), body.getNumBytesAsUTF8());
        return r;
    }

    RemoteServer::Response json (const juce::String& body)     { return text (200, "application/json; charset=utf-8", body); }

    const char* reason (int status)
    {
        switch (status)
        {
            case 200: return "OK";
            case 400: return "Bad Request";
            case 404: return "Not Found";
            case 413: return "Payload Too Large";
            default:  return "Error";
        }
    }

    bool writeAll (juce::StreamingSocket& socket, const void* data, int size)
    {
        const auto* bytes = static_cast<const char*> (data);

        while (size > 0)
        {
            if (socket.waitUntilReady (false, 5000) != 1)
                return false;

            const int sent = socket.write (bytes, size);

            if (sent <= 0)
                return false;

            bytes += sent;
            size -= sent;
        }

        return true;
    }
}

RemoteServer::RemoteServer (RemoteApi& a) : juce::Thread ("Remote screen"), api (a)
{
    api.onRigChanged = [this] { rigChanged = true; };
}

RemoteServer::~RemoteServer()
{
    alive->store (false);
    api.onRigChanged = nullptr;
    stop();
}

juce::String RemoteServer::start (int wantedPort)
{
    stop();

    if (! listener.createListener (wantedPort))
        return "Could not open port " + juce::String (wantedPort) + ". Another program may be using it: try another number.";

    boundPort.store (listener.getBoundPort());
    listening.store (true);
    refreshNow();
    startThread();
    startTimer (100);
    return {};
}

void RemoteServer::stop()
{
    stopTimer();
    listening.store (false);
    signalThreadShouldExit();
    listener.close();
    stopThread (3000);

    std::vector<Connection> waiting;
    {
        const std::lock_guard<std::mutex> lock (threadLock);
        waiting.swap (threads);
    }

    // A connection thread may be waiting for the message thread (this one) to carry out a command;
    // it gives up after a moment once 'listening' is false, so these joins are short.
    for (auto& c : waiting)
        if (c.thread.joinable())
            c.thread.join();

    boundPort.store (0);
}

RemoteServer::AddressKind RemoteServer::kindOf (const juce::IPAddress& a)
{
    if (a.isNull() || a.isIPv6)
        return AddressKind::notAnAddress;

    const int b0 = a.address[0], b1 = a.address[1];

    if (b0 == 127)                              return AddressKind::thisComputerOnly;
    if (b0 == 0 || b0 >= 224)                   return AddressKind::notAnAddress;      // group and broadcast numbers: no computer answers at them
    if (b0 == 169 && b1 == 254)                 return AddressKind::noNetwork;         // a socket or adapter that was given no address by a router
    if (b0 == 192 && b1 == 168)                 return AddressKind::home;
    if (b0 == 10)                               return AddressKind::home;
    if (b0 == 172 && b1 >= 16 && b1 <= 31)      return AddressKind::home;
    return AddressKind::other;
}

juce::StringArray RemoteServer::usable (const juce::Array<juce::IPAddress>& all, juce::StringArray* leftOut)
{
    juce::StringArray home, other;

    for (const auto& a : all)
    {
        const auto kind = kindOf (a);
        const auto text = a.toString();

        if (kind == AddressKind::home)             home.addIfNotAlreadyThere (text);
        else if (kind == AddressKind::other)       other.addIfNotAlreadyThere (text);
        else if (leftOut != nullptr && kind == AddressKind::noNetwork)
            leftOut->addIfNotAlreadyThere (text + " (a socket with no network on it)");
        else if (leftOut != nullptr && kind == AddressKind::notAnAddress && ! a.isNull())
            leftOut->addIfNotAlreadyThere (text + " (not a computer's address)");
    }

    home.addArray (other);      // a home or venue network's address first: it is nearly always the one wanted
    return home;
}

juce::StringArray RemoteServer::addresses() const
{
    juce::StringArray list;

    for (const auto& a : usable (juce::IPAddress::getAllAddresses (false)))
        list.add ("http://" + a + ":" + juce::String (port()));

    return list;
}

double RemoteServer::secondsSinceRequest() const
{
    const auto last = lastRequestMs.load();
    return last == 0 ? -1.0 : (double) (juce::Time::currentTimeMillis() - last) / 1000.0;
}

juce::String RemoteServer::reportText() const
{
    juce::String t = "--- Remote screen (phone and tablet) ---\n";

    if (! isRunning())
        return t + "Off. No port is open. Switch it on from the Remote screen tab.\n" + api.gearNamesReport();

    t << "On, port " << port() << ". Addresses to type into a phone or tablet on the same network: "
      << (addresses().isEmpty() ? juce::String ("none (this computer is not on a network)") : addresses().joinIntoString (", ")) << "\n";

    juce::StringArray leftOut;
    usable (juce::IPAddress::getAllAddresses (false), &leftOut);

    if (! leftOut.isEmpty())
        t << "Left out of that list, because no phone can reach them: " << leftOut.joinIntoString (", ") << "\n";

    const auto since = secondsSinceRequest();
    t << "Requests answered: " << requestsServed() << ", commands carried out: " << api.commandsDone()
      << (since < 0.0 ? juce::String (". No page has connected yet.") : ". A page last asked " + juce::String (since, 1) + " s ago.") << "\n";
    // Each browser keeps up to six connections open; a phone that could not get in while a tablet and the laptop were
    // (Tom, 7 Dec 2026) is told apart from a Wi-Fi fault by these two figures.
    t << "Connections open now: " << openConnections.load() << ", most at once since the start: " << mostOpen.load() << " of " << mostConnections
      << ", turned away because every one was taken: " << turnedAway.load() << ".\n";
    t << api.gearNamesReport();
    return t;
}

//==============================================================================
juce::File RemoteServer::settingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("GigRig").getChildFile ("remote.txt");
}

RemoteServer::Settings RemoteServer::loadSettings()
{
    Settings s;

    for (const auto& line : juce::StringArray::fromLines (settingsFile().loadFileAsString()))
    {
        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim();
        const auto value = line.fromFirstOccurrenceOf ("=", false, false).trim();

        if (key == "on")        s.on = value.getIntValue() != 0;
        if (key == "port")      s.port = juce::jlimit (1024, 65535, value.getIntValue());
    }

    return s;
}

void RemoteServer::saveSettings (const Settings& s)
{
    settingsFile().getParentDirectory().createDirectory();
    settingsFile().replaceWithText ("# GigRig: the remote screen (docs/remote.md)\non = " + juce::String (s.on ? 1 : 0) + "\nport = " + juce::String (s.port) + "\n");
}

//==============================================================================
void RemoteServer::refreshNow()
{
    auto body = juce::JSON::toString (api.state(), true);
    auto live = juce::JSON::toString (api.live(), true);

    const std::lock_guard<std::mutex> lock (textLock);

    if (body != stateBody)
    {
        stateBody = std::move (body);
        ++stateVersion;
        stateText = "{\"v\":" + juce::String (stateVersion) + ",\"s\":" + stateBody + "}";
    }

    liveText = "{\"v\":" + juce::String (stateVersion) + ",\"l\":" + live + "}";
}

void RemoteServer::timerCallback()
{
    ++ticks;

    if (rigChanged && ticks % 3 == 0)
    {
        rigChanged = false;

        if (onRigChanged != nullptr)
            onRigChanged();
    }

    // Nobody looking: do nothing at all.
    if (lastRequestMs.load() == 0 || juce::Time::currentTimeMillis() - lastRequestMs.load() > activeWindowMs)
        return;

    if (ticks % 5 == 0)
    {
        refreshNow();       // the whole state twice a second: this is how a change made on the rig's own window reaches the page
        return;
    }

    auto live = juce::JSON::toString (api.live(), true);
    const std::lock_guard<std::mutex> lock (textLock);
    liveText = "{\"v\":" + juce::String (stateVersion) + ",\"l\":" + live + "}";
}

juce::var RemoteServer::onMessageThread (const juce::var& command)
{
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
    {
        auto result = api.command (command);
        refreshNow();
        return result;
    }

    struct Job
    {
        juce::WaitableEvent finished;
        juce::var result;
    };

    auto job = std::make_shared<Job>();

    juce::MessageManager::callAsync ([this, job, command, stillThere = alive]
    {
        if (stillThere->load())
        {
            job->result = api.command (command);
            refreshNow();
        }

        job->finished.signal();
    });

    for (int waited = 0; waited < 5000; waited += 100)
    {
        if (job->finished.wait (100))
            return job->result;

        if (! listening.load())
            break;
    }

    auto* o = new juce::DynamicObject();
    o->setProperty ("ok", false);
    o->setProperty ("error", "The rig did not answer in time. It may be busy; try again.");
    return juce::var (o);
}

bool RemoteServer::isThisComputer (const juce::String& peer, bool throughSecureDoor)
{
    // Only the loopback addresses: a request from any other machine (a tablet, a phone, anything on the home Wi-Fi) is not.
    // The rig's https door (linux/rig-https.sh, 20 Dec 2026) is a program on this computer that passes on the tablet's
    // requests, so they arrive from 127.0.0.1; it marks every one with "X-GigRig-Via" (written over whatever the tablet
    // sent), and a marked request is never this computer's own screen.
    if (throughSecureDoor)
        return false;

    return peer.startsWith ("127.") || peer == "::1" || peer == "::ffff:127.0.0.1";
}

RemoteServer::Response RemoteServer::handle (const juce::String& method, const juce::String& fullPath, const juce::String& body, bool fromThisComputer)
{
    ++requests;
    lastRequestMs.store (juce::Time::currentTimeMillis());
    const auto path = fullPath.upToFirstOccurrenceOf ("?", false, false);

    if (method != "GET" && method != "POST")
        return text (405, "text/plain; charset=utf-8", "This page only reads (GET) and sends commands (POST).");

    if (path == "/api/live" || path == "/api/state")
    {
        const std::lock_guard<std::mutex> lock (textLock);
        return json (path == "/api/live" ? liveText : stateText);
    }

    if (path == "/api/cmd")
    {
        if (method != "POST")
            return text (400, "text/plain; charset=utf-8", "Send commands with POST.");

        const auto command = juce::JSON::parse (body);

        if (! command.isObject())
            return json ("{\"ok\":false,\"error\":\"The command did not arrive whole.\"}");

        // Whether the order came from this computer (the board's own screen) is the server's word alone: whatever the
        // page sent under "_here" is replaced. Only the Wi-Fi password asks (RemoteApi::command, "wifi.").
        command.getDynamicObject()->setProperty ("_here", fromThisComputer);

        // A switch press goes straight in, like a click on the window's own switches.
        if (command.getProperty ("op", {}).toString() == "pedal")
        {
            api.pedal ((int) command.getProperty ("sw", -1), (bool) command.getProperty ("down", false));
            return json ("{\"ok\":true,\"note\":\"\"}");
        }

        auto result = onMessageThread (command);
        int v = 0;
        {
            const std::lock_guard<std::mutex> lock (textLock);
            v = stateVersion;
        }

        if (auto* o = result.getDynamicObject())
            o->setProperty ("v", v);

        return json (juce::JSON::toString (result, true));
    }

    // A footswitch screen's picture (docs/remote.md, "The board look"): /api/tile?sw=N&f=0|1&k=<word from live tiles>.
    if (path == "/api/tile")
    {
        const auto query = fullPath.fromFirstOccurrenceOf ("?", false, false);
        int sw = -1;
        bool half = false;

        for (const auto& part : juce::StringArray::fromTokens (query, "&", {}))
        {
            if (part.startsWith ("sw="))    sw = part.substring (3).getIntValue();
            if (part == "f=1")              half = true;
        }

        Response r;

        if (! api.tilePicture (sw, half, r.body))
            return text (404, "text/plain; charset=utf-8", "No such switch picture.");

        r.type = "image/png";
        r.keepable = true;      // the address carries the tile's word, so it never names another picture (27 Dec 2026: no-store made a phone fetch every flash again)
        return r;
    }

    if (path == "/api/report")
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("op", "report");
        const auto result = onMessageThread (juce::var (o));
        return text (200, "text/plain; charset=utf-8", result.getProperty ("note", {}).toString());
    }

    // The page itself: the files in remote/, built into the app.
    const auto wanted = path == "/" ? juce::String ("index.html") : path.fromLastOccurrenceOf ("/", false, false);

    for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
        if (wanted == BinaryData::originalFilenames[i])
        {
            // Only the page's own files are handed out, never the amp models or presets built in beside them. The tablet
            // app's description, its two icons and the logo of its loading screen too (docs/tablet-app.md), and no other picture.
            if (! (wanted.endsWith (".html") || wanted.endsWith (".js") || wanted.endsWith (".css") || wanted.endsWith (".svg")
                   || wanted == "manifest.webmanifest" || wanted == "icon-192.png" || wanted == "icon-512.png" || wanted == "logo.png"))
                break;

            int size = 0;
            const char* data = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size);
            Response r;
            r.type = typeFor (wanted);
            r.body.append (data, (size_t) size);
            return r;
        }

    return text (404, "text/plain; charset=utf-8", "Nothing here. The control page is at /");
}

int RemoteServer::idleAllowanceMs (int open) noexcept
{
    // A browser holds its connections open between requests. With room to spare they may sit for half a minute; once half
    // are taken a quiet one is let go after three seconds, and with three quarters taken after one, so several screens at
    // once (the board, a tablet, a phone, the laptop) never fill the list with connections nobody is using.
    return open > mostConnections * 3 / 4 ? 1000 : open > mostConnections / 2 ? 3000 : 30000;
}

//==============================================================================
void RemoteServer::run()
{
    while (! threadShouldExit())
    {
        std::unique_ptr<juce::StreamingSocket> connection (listener.waitForNextConnection());

        if (connection == nullptr)
        {
            if (! threadShouldExit())
                wait (50);

            continue;
        }

        if (openConnections.load() >= maxConnections)
        {
            ++turnedAway;
            continue;       // too many at once: this one is closed again
        }

        mostOpen.store (juce::jmax (mostOpen.load(), ++openConnections));
        const std::lock_guard<std::mutex> lock (threadLock);

        // Finished threads are tidied away as new ones arrive.
        for (auto it = threads.begin(); it != threads.end();)
        {
            if (it->finished->load())
            {
                it->thread.join();
                it = threads.erase (it);
            }
            else
            {
                ++it;
            }
        }

        auto finished = std::make_shared<std::atomic<bool>> (false);
        threads.push_back ({ std::thread ([this, finished, c = std::move (connection)]() mutable
        {
            serve (std::move (c));
            --openConnections;
            finished->store (true);
        }), finished });
    }
}

void RemoteServer::serve (std::unique_ptr<juce::StreamingSocket> socket)
{
    juce::MemoryBlock pending;
    char chunk[4096];
    int idleMs = 0;

    while (listening.load() && socket->isConnected())
    {
        // ---- read one request: headers, then as many body bytes as Content-Length says ----
        int headerEnd = -1;

        for (;;)
        {
            const auto view = juce::String::fromUTF8 (static_cast<const char*> (pending.getData()), (int) pending.getSize());
            headerEnd = view.indexOf ("\r\n\r\n");

            if (headerEnd >= 0 || (int) pending.getSize() > 16384)
                break;

            const int ready = socket->waitUntilReady (true, 250);

            if (ready < 0 || ! listening.load())
                return;

            if (ready == 0)
            {
                idleMs += 250;

                if (idleMs > idleAllowanceMs (openConnections.load()))
                    return;         // a page that has gone quiet: let the connection go

                continue;
            }

            const int got = socket->read (chunk, sizeof (chunk), false);

            if (got <= 0)
                return;

            idleMs = 0;
            pending.append (chunk, (size_t) got);
        }

        if (headerEnd < 0)
            return;

        // Headers are plain ASCII, so characters and bytes are the same up to here.
        const auto head = juce::String::fromUTF8 (static_cast<const char*> (pending.getData()), headerEnd);
        const auto lines = juce::StringArray::fromLines (head);
        const auto first = juce::StringArray::fromTokens (lines[0], " ", "");
        int length = 0;
        bool close = false;
        bool throughSecureDoor = false;

        for (int i = 1; i < lines.size(); ++i)
        {
            const auto name = lines[i].upToFirstOccurrenceOf (":", false, false).trim().toLowerCase();
            const auto value = lines[i].fromFirstOccurrenceOf (":", false, false).trim();

            if (name == "content-length")   length = value.getIntValue();
            if (name == "connection")       close = value.equalsIgnoreCase ("close");
            if (name == "x-gigrig-via")     throughSecureDoor = true;
        }

        Response response;

        if (first.size() < 2)
        {
            response = text (400, "text/plain; charset=utf-8", "Not understood.");
            close = true;
        }
        else if (length < 0 || length > maxBodyBytes)
        {
            response = text (413, "text/plain; charset=utf-8", "Too much.");
            close = true;
        }
        else
        {
            const size_t bodyStart = (size_t) headerEnd + 4;

            while (pending.getSize() < bodyStart + (size_t) length)
            {
                if (socket->waitUntilReady (true, 3000) != 1)
                    return;

                const int got = socket->read (chunk, sizeof (chunk), false);

                if (got <= 0)
                    return;

                pending.append (chunk, (size_t) got);
            }

            const auto body = juce::String::fromUTF8 (static_cast<const char*> (pending.getData()) + bodyStart, length);
            pending.removeSection (0, bodyStart + (size_t) length);
            response = handle (first[0], first[1], body, isThisComputer (socket->getHostName(), throughSecureDoor));
        }

        juce::String header;
        header << "HTTP/1.1 " << response.status << " " << reason (response.status) << "\r\n"
               << "Content-Type: " << response.type << "\r\n"
               << "Content-Length: " << (int) response.body.getSize() << "\r\n"
               << "Cache-Control: " << (response.keepable ? "max-age=86400, immutable" : "no-store") << "\r\n"
               << "Connection: " << (close ? "close" : "keep-alive") << "\r\n\r\n";

        if (! writeAll (*socket, header.toRawUTF8(), (int) header.getNumBytesAsUTF8())
            || ! writeAll (*socket, response.body.getData(), (int) response.body.getSize())
            || close)
            return;
    }
}

} // namespace gigrig
