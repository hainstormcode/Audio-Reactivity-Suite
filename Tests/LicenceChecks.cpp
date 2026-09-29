// Checks for activation (Source/Licence.*, ActivationPanel): licence files
// signed with a test key, keeping and finding the licence, and the editor
// staying covered until a licence is installed. With
//   --server <url> --code <code> --other-product-code <code> --key <hex>
// (activation/server/e2e.mjs passes them) it also activates online against a
// real activation server, as a buyer would.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/Licence.h"
#include "../Source/ActivationPanel.h"
#include <monocypher-ed25519.h>
#include <iostream>
#include <stdexcept>

namespace
{
void require(bool condition, const juce::String& description)
{
    if (!condition) throw std::runtime_error(description.toStdString());
}

struct TestKey
{
    uint8_t secret[64] {};
    uint8_t publicKey[32] {};

    explicit TestKey(uint8_t fill)
    {
        uint8_t seed[32];
        std::fill(std::begin(seed), std::end(seed), fill);
        crypto_ed25519_key_pair(secret, publicKey, seed); // (Wipes the seed.)
    }

    juce::String hex() const { return juce::String::toHexString(publicKey, 32, 0); }

    // A licence file as the server writes it.
    juce::String licence(const juce::String& payload) const
    {
        uint8_t signature[64];
        crypto_ed25519_sign(signature, secret, reinterpret_cast<const uint8_t*>(payload.toRawUTF8()), payload.getNumBytesAsUTF8());
        auto* file = new juce::DynamicObject();
        const juce::var holder(file);
        file->setProperty("about", "test licence");
        file->setProperty("payload", juce::Base64::toBase64(payload.toRawUTF8(), payload.getNumBytesAsUTF8()));
        file->setProperty("signature", juce::Base64::toBase64(signature, 64));
        return juce::JSON::toString(holder);
    }
};

juce::String payloadFor(const juce::String& product, int version = 1)
{
    return "{\"v\":" + juce::String(version) + ",\"product\":\"" + product
         + "\",\"id\":\"0123456789abcdef\",\"licensee\":\"Jane Doe\",\"email\":\"jane@example.com\",\"issued\":\"2026-09-29\"}";
}

template <typename Type>
Type* find(juce::Component& root)
{
    if (auto* found = dynamic_cast<Type*>(&root)) return found;
    for (auto* child : root.getChildren())
        if (auto* found = find<Type>(*child)) return found;
    return nullptr;
}

juce::String argument(const juce::StringArray& arguments, const juce::String& name)
{
    const int index = arguments.indexOf(name);
    return index >= 0 ? arguments[index + 1] : juce::String();
}
}

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray arguments;
    for (int i = 1; i < argc; ++i) arguments.add(argv[i]);
    const auto scratch = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("licence-checks");
    scratch.deleteRecursively();
    scratch.createDirectory();
    PresetManager::setLibraryDirectoryForTesting(scratch.getChildFile("library"));
    try
    {
        const auto product = juce::String(Edition::productName).toLowerCase();
        const TestKey key(7), otherKey(9);
        Licence::setLicenceDirectoryForTesting(scratch.getChildFile("licence"));
        Licence::setPublicKeysForTesting({ otherKey.hex(), key.hex() });

        // Reading licence files: the signature and the product, nothing else.
        juce::String whyNot;
        const auto details = Licence::verify(key.licence(payloadFor(product)), whyNot);
        require(details.has_value() && details->licensee == "Jane Doe" && details->owner() == "Jane Doe (jane@example.com)"
                    && details->issued == "2026-09-29", "a licence signed with a built-in key is valid: " + whyNot);
        const auto good = key.licence(payloadFor(product));
        const auto tampered = good.replace(juce::Base64::toBase64(payloadFor(product).toRawUTF8(), payloadFor(product).getNumBytesAsUTF8()),
                                           juce::Base64::toBase64(payloadFor(product).replace("Jane", "Joan").toRawUTF8(),
                                                                  payloadFor(product).getNumBytesAsUTF8()));
        require(tampered != good && !Licence::verify(tampered, whyNot) && whyNot.contains("not valid"), "a changed licence is refused");
        require(!Licence::verify(TestKey(3).licence(payloadFor(product)), whyNot), "a licence signed with another key is refused");
        const auto otherProduct = product == "lyricvst" ? juce::String("audiolab") : juce::String("lyricvst");
        require(!Licence::verify(key.licence(payloadFor(otherProduct)), whyNot) && whyNot.contains("is for"),
                "the other product's licence is refused, saying so: " + whyNot);
        require(!Licence::verify(key.licence(payloadFor(product, 2)), whyNot) && whyNot.contains("newer"),
                "a licence from a newer format asks for an update");
        require(!Licence::verify("hello", whyNot) && whyNot.contains("not a licence"), "junk is not a licence");
        require(Licence::tidyCode(" lyrc-abcde-fghjk-mnpqr-stvwx ") == "LYRC-ABCDE-FGHJK-MNPQR-STVWX"
                    && Licence::tidyCode("hello").isEmpty() && Licence::tidyCode("ABCDE FGHJK MNPQR STVWX").isNotEmpty(),
                "typed codes are tidied, and non-codes caught before going online");

        // Builds that do not ask for activation are always unlocked.
        Licence::setRequiredForTesting(false);
        require(Licence::isUnlocked(), "a build without activation is unlocked");
        Licence::setRequiredForTesting(true);
        require(!Licence::isUnlocked() && !Licence::installed(), "a build with activation starts locked");
        require(Licence::install(TestKey(3).licence(payloadFor(product))).failed() && !Licence::licenceFile().exists(),
                "an invalid licence is not kept");

        // The editor stays covered until a licence is installed.
        {
            LyricVSTAudioProcessor processor;
            LyricVSTAudioProcessorEditor editor(processor);
            editor.setSize(1280, 820);
            auto* panel = find<ActivationPanel>(editor);
            require(editor.isAwaitingActivation() && panel != nullptr && panel->isVisible()
                        && panel->getBounds() == editor.getLocalBounds(), "the activation panel covers the editor");
            require(editor.getChildren().getLast() == panel, "nothing is drawn over it");
            require(find<LyricPreview>(editor) != nullptr && !find<LyricPreview>(editor)->isVisible(), "the preview does not run");
            panel->activate("not a code");
            require(!panel->isActivating() && panel->getStatus().contains("does not look like"), "a mistyped code is caught at once");
            if (const auto dump = juce::SystemStats::getEnvironmentVariable("LICENCE_DUMP", {}); dump.isNotEmpty())
            {
                // LICENCE_DUMP=<dir>: the activation screen, for review.
                juce::Image window(juce::Image::RGB, editor.getWidth(), editor.getHeight(), true);
                juce::Graphics g(window);
                editor.paintEntireComponent(g, true);
                juce::File file(dump + "/" + Edition::productName + "-activation.png");
                file.deleteFile();
                juce::FileOutputStream out(file);
                juce::PNGImageFormat().writeImageToStream(window, out);
            }
            panel->useLicenceText(TestKey(3).licence(payloadFor(product)));
            require(panel->getStatus().contains("not valid") && Licence::installed() == std::nullopt, "a bad licence file is refused");
            editor.timerCallback();
            require(editor.isAwaitingActivation(), "still covered");
            panel->useLicenceText(good);
            require(panel->getStatus().contains("Activated") && Licence::licenceFile().existsAsFile(), "a good licence file activates");
            editor.timerCallback();
            require(!editor.isAwaitingActivation() && find<ActivationPanel>(editor) == nullptr, "the editor opens once activated");
        }
        {
            // Forever after: read from disk, no server, no expiry.
            Licence::setLicenceDirectoryForTesting(scratch.getChildFile("licence"));
            require(Licence::isUnlocked() && Licence::installed()->licensee == "Jane Doe", "the kept licence is found again");
            LyricVSTAudioProcessor processor;
            LyricVSTAudioProcessorEditor editor(processor);
            require(!editor.isAwaitingActivation(), "an activated copy opens straight away");
        }

        // Online, against a real activation server (activation/server/e2e.mjs).
        if (const auto server = argument(arguments, "--server"); server.isNotEmpty())
        {
            Licence::setPublicKeysForTesting({ argument(arguments, "--key") });
            Licence::setLicenceDirectoryForTesting(scratch.getChildFile("online"));
            Licence::setServerForTesting(server);
            require(!Licence::isUnlocked(), "not activated yet");

            auto refused = Licence::Activation(argument(arguments, "--other-product-code")).waitForResult();
            require(refused.failed() && refused.getErrorMessage().contains("is for"), "the server explains a refusal: "
                        + refused.getErrorMessage());
            refused = Licence::Activation("LYRC-00000-00000-00000-00000").waitForResult();
            require(refused.failed() && refused.getErrorMessage().contains("not found"), "an unknown code: " + refused.getErrorMessage());

            LyricVSTAudioProcessor processor;
            LyricVSTAudioProcessorEditor editor(processor);
            auto* panel = find<ActivationPanel>(editor);
            require(panel != nullptr, "the activation panel is shown");
            panel->activate(argument(arguments, "--code").toLowerCase());
            require(panel->isActivating(), "the code goes to the server");
            for (int i = 0; i < 500 && panel->isActivating(); ++i)
            {
                juce::Thread::sleep(20);
                panel->update();
            }
            require(!panel->isActivating() && panel->getStatus().contains("Activated"), "activated online: " + panel->getStatus());
            editor.timerCallback();
            require(!editor.isAwaitingActivation() && Licence::installed()->product == product, "the editor opens");

            // The server is never asked again: even gone, the licence works.
            Licence::setServerForTesting("http://127.0.0.1:9");
            Licence::setLicenceDirectoryForTesting(scratch.getChildFile("online"));
            require(Licence::isUnlocked(), "the licence works with the server gone");
            Licence::setLicenceDirectoryForTesting(scratch.getChildFile("elsewhere"));
            const auto offline = Licence::Activation(argument(arguments, "--code")).waitForResult();
            require(offline.failed() && offline.getErrorMessage().contains("Could not reach"),
                    "no server, no network: said plainly: " + offline.getErrorMessage());
            {
                // Cancelling (closing the editor mid-request) returns at once.
                const auto started = juce::Time::getMillisecondCounterHiRes();
                {
                    Licence::Activation cancelled(argument(arguments, "--code"));
                }
                require(juce::Time::getMillisecondCounterHiRes() - started < 2000.0, "cancelling an activation is quick");
            }
            std::cout << "Online activation against the activation server passed\n";
        }

        scratch.deleteRecursively();
        std::cout << Edition::productName << " licences: signatures, products, keeping the licence and the activation panel passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
