#include "JsonRpcServer.h"
#include "../Utils/AppLogger.h"

JsonRpcServer::JsonRpcServer(int p) : port(p) {}

JsonRpcServer::~JsonRpcServer() { stop(); }

void JsonRpcServer::start(CommandDispatcher& dispatcher)
{
    if (running.load()) return;

    listenerSocket = std::make_unique<juce::StreamingSocket>();
    if (!listenerSocket->createListener(port))
    {
        MIXO_LOG("rpc: failed to create listener on port " << port);
        listenerSocket = nullptr;
        return;
    }

    running.store(true);
    serverThread = std::thread([this, &dispatcher] { serverLoop(dispatcher); });
}

void JsonRpcServer::stop()
{
    running.store(false);

    // Closing the listening socket unblocks accept() in serverLoop so the
    // thread can observe running==false and exit; without this, a blocking
    // accept() would keep the thread alive and join() would hang forever.
    if (listenerSocket != nullptr)
        listenerSocket->close();

    if (serverThread.joinable())
        serverThread.join();

    // No new client threads can appear after the server thread has joined.
    // Close every live client socket (unblocks the clients' reads so they
    // observe running==false and exit), then join the client threads so none
    // of them outlives the CommandDispatcher they reference. A client thread
    // removes its socket from `clients` (under the lock) BEFORE deleting it,
    // so a pointer held here is always to a live socket.
    {
        const std::lock_guard<std::mutex> guard(clientsMutex);
        for (auto* client : clients)
            client->close();
    }
    for (auto& t : clientThreads)
        if (t.joinable())
            t.join();
    clientThreads.clear();
    {
        const std::lock_guard<std::mutex> guard(clientsMutex);
        clients.clear();
    }

    listenerSocket = nullptr;
}

void JsonRpcServer::serverLoop(CommandDispatcher& dispatcher)
{
    auto& server = *listenerSocket;

    MIXO_LOG("rpc: listening on port " << port);

    while (running.load())
    {
        // waitForNextConnection() calls accept(), which is blocking while the
        // socket is in the default blocking mode.  It returns nullptr when the
        // socket has been closed by stop() (or when no connection is pending
        // — the 10 ms sleep is a last-resort idle back-off).
        if (auto* client = server.waitForNextConnection())
        {
            {
                const std::lock_guard<std::mutex> guard(clientsMutex);
                clients.push_back(client);
            }
            clientThreads.emplace_back([this, client, &dispatcher]
            {
                handleClient(client, dispatcher);
                // Detach this socket from the live set before deleting it:
                // stop() may be closing every client concurrently.
                {
                    const std::lock_guard<std::mutex> guard(clientsMutex);
                    clients.erase(std::remove(clients.begin(), clients.end(), client),
                                  clients.end());
                }
            });
        }
        else
        {
            juce::Thread::sleep(10);
        }
    }
}

void JsonRpcServer::handleClient(juce::StreamingSocket* client, CommandDispatcher& dispatcher)
{
    juce::String buffer;
    char chunk[4096];
    // A client that never sends '\n' must not grow the buffer without bound.
    constexpr int maxBufferedBytes = 1 << 20; // 1 MiB

    while (running.load() && client->isConnected())
    {
        // Wait for readability: a socket is almost always writable, so
        // waitUntilReady(false) returns immediately and the loop would spin at
        // 100% CPU (and never actually sleep the 100 ms). Waiting for
        // readability only returns when data (or EOF/error) is pending.
        if (!client->waitUntilReady(true, 100))
            continue;

        const int bytesRead = client->read(chunk, (int) sizeof(chunk), false);
        if (bytesRead > 0)
        {
            buffer += juce::String::fromUTF8(chunk, bytesRead);
            if (buffer.getNumBytesAsUTF8() > maxBufferedBytes)
            {
                MIXO_LOG("rpc: client buffer overflow (no newline sent), disconnecting");
                break;
            }

            int newlinePos;
            while ((newlinePos = buffer.indexOfChar('\n')) >= 0)
            {
                juce::String line = buffer.substring(0, newlinePos);
                buffer = buffer.substring(newlinePos + 1);

                juce::var request;
                const auto parseResult = juce::JSON::parse(line, request);
                if (parseResult.wasOk())
                {
                    const auto response = dispatcher.dispatch(request);
                    const auto responseStr = juce::JSON::toString(response) + "\n";
                    client->write(responseStr.toRawUTF8(), (int) responseStr.getNumBytesAsUTF8());
                }
                else
                {
                    // JSON-RPC 2.0 parse error (id null since we could not read one)
                    const auto responseStr = juce::String(
                        "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"Parse error\"}}\n");
                    client->write(responseStr.toRawUTF8(), (int) responseStr.getNumBytesAsUTF8());
                }
            }
        }
        else
        {
            // bytesRead == 0 means the peer closed the connection (JUCE
            // returns -1 for a transient EAGAIN, 0 only on EOF); < 0 is a read
            // error. Either way, stop looping: a closed socket stays readable
            // forever, so without this break the loop would spin at full CPU.
            break;
        }
    }

    delete client;
}
