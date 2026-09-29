#pragma once

#include <juce_core/juce_core.h>
#include <atomic>
#include <mutex>
#include <optional>

// One-time online activation (ACTIVATION.md). The buyer's activation code is
// sent to the activation server once; it answers with a licence file signed
// with the server's Ed25519 key, which is kept on this computer. From then on
// the plug-in and the app only check that file's signature against the public
// keys built into them: offline, never expiring, never asking anything again.
// A licence file also works on its own (the buyer can copy it to another
// computer, or support can send one to someone who is never online).
namespace Licence
{
struct Details
{
    juce::String product, id, licensee, email, issued;
    // "Jane Doe (jane@example.com)", or whichever is known.
    juce::String owner() const;
};

// Whether this build asks for activation (CMake: LYRICVST_ACTIVATION).
bool isRequired();
// Activated, or a build that does not ask. Cheap enough for a timer: the
// licence file is read once, then again at most once a second until found.
bool isUnlocked();
// The installed licence.
std::optional<Details> installed();
// Where the licence is kept (per user, beside the presets):
// <user library>/Hainstorm/<product>/<product>.licence. A licence in the same
// place under the all-users folder (/Library, C:\ProgramData) works too.
juce::File licenceFile();

// Checks a licence file's text: the signature and the product. Nothing else.
std::optional<Details> verify(const juce::String& licenceText, juce::String& whyNot);
// Checks and keeps a licence file's text.
juce::Result install(const juce::String& licenceText);

// Tidies a typed activation code; empty when it cannot be one.
juce::String tidyCode(const juce::String& typed);
bool canActivateOnline(); // An activation server is configured.
juce::String purchaseUrl(); // Where to buy this product (may be empty).

// The online step, on its own thread: sends the code, keeps the licence that
// comes back. Deleting it cancels the request.
class Activation final : private juce::Thread
{
public:
    explicit Activation(const juce::String& code);
    ~Activation() override;
    bool isFinished() const { return finished.load(); }
    juce::Result getResult() const;
    // Waits for the answer (tests).
    juce::Result waitForResult();

private:
    void run() override;
    const juce::String code;
    std::atomic<bool> finished { false };
    mutable std::mutex lock;
    juce::Result result = juce::Result::ok();
    juce::WebInputStream* stream = nullptr;
};

// Tests: pretend a build that requires activation, use other keys, another
// server and a scratch folder (never the real licence).
void setRequiredForTesting(bool required);
void setPublicKeysForTesting(const juce::StringArray& hexKeys);
void setServerForTesting(const juce::String& activationUrl);
void setLicenceDirectoryForTesting(const juce::File& directory);
}
