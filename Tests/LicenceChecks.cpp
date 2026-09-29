// Checks for activation (Source/Licence.*, ActivationPanel, DemoExport.h):
// licence files signed with a test key, keeping and finding the licence, and
// the demo (watermarked exports at the default settings) until activated. With
//   --server <url> --code <code> --other-product-code <code> --key <hex>
// (activation/server/e2e.mjs passes them) it also activates online against a
// real activation server, as a buyer would.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/Licence.h"
#include "../Source/ActivationPanel.h"
#include "../Source/DemoExport.h"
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
Type* find(juce::Component& root, std::function<bool(Type&)> matches = {})
{
    if (auto* found = dynamic_cast<Type*>(&root); found != nullptr && (!matches || matches(*found))) return found;
    for (auto* child : root.getChildren())
        if (auto* found = find<Type>(*child, matches)) return found;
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

        // A demo copy: the whole editor works; exports carry the watermark
        // at the default settings, whatever the export page asked for.
        require(DemoExport::isDemo(), "not activated: a demo");
        {
            VideoExporter::ExportSettings asked;
            asked.width = 3840;
            asked.height = 2160;
            asked.fps = 60;
            asked.bitrate = 80000000;
            asked.hardwareEncoding = true;
            asked.outputPath = scratch.getChildFile("video.mov").getFullPathName();
            const auto used = DemoExport::limit(asked);
            require(used.width == 1920 && used.height == 1080 && used.fps == 30 && used.bitrate == 20000000
                        && !used.hardwareEncoding && used.outputPath.endsWith(".mp4")
                        && used.watermark == juce::String(Edition::productName) + " by hainstorm",
                    "a demo export uses the default settings and the watermark");
            asked.width = 2160;
            asked.height = 3840;
            require(DemoExport::limit(asked).width == 1080 && DemoExport::limit(asked).height == 1920, "portrait stays portrait (1080 x 1920)");
            asked.width = 2160;
            asked.height = 2700;
            require(DemoExport::limit(asked).width == 1080 && DemoExport::limit(asked).height == 1350, "4:5 stays 4:5 (1080 x 1350)");

            // The watermark covers the whole frame, not one corner.
            juce::Image frame(juce::Image::ARGB, 640, 360, true);
            {
                juce::Graphics g(frame);
                g.fillAll(juce::Colours::black);
                DemoExport::drawWatermark(g, 640, 360, DemoExport::watermarkText());
            }
            for (const auto& quarter : { juce::Rectangle<int>(0, 0, 320, 180), juce::Rectangle<int>(320, 0, 320, 180),
                                         juce::Rectangle<int>(0, 180, 320, 180), juce::Rectangle<int>(320, 180, 320, 180) })
            {
                int marked = 0;
                for (int y = quarter.getY(); y < quarter.getBottom(); ++y)
                    for (int x = quarter.getX(); x < quarter.getRight(); ++x)
                        marked += frame.getPixelAt(x, y).getBrightness() > 0.15f ? 1 : 0;
                require(marked > 400, "the watermark reaches every part of the frame (" + juce::String(marked) + " px)");
            }
            if (const auto dump = juce::SystemStats::getEnvironmentVariable("LICENCE_DUMP", {}); dump.isNotEmpty())
            {
                juce::File file(dump + "/" + Edition::productName + "-watermark.png");
                file.deleteFile();
                juce::FileOutputStream out(file);
                juce::PNGImageFormat().writeImageToStream(frame, out);
            }
        }
        {
            LyricVSTAudioProcessor processor;
            LyricVSTAudioProcessorEditor editor(processor);
            editor.setSize(1280, 820);
            require(!editor.isAwaitingActivation() && find<ActivationPanel>(editor) == nullptr, "a demo opens straight into the editor");
            editor.openExportPanel();
            auto* exportPage = find<ExportPanel>(editor);
            auto* resolution = find<juce::ComboBox>(editor, [](juce::ComboBox& box) { return box.getTitle() == "Video resolution"; });
            auto* activate = find<juce::TextButton>(editor, [](juce::TextButton& b) { return b.getButtonText() == "Activate..."; });
            require(exportPage != nullptr && resolution != nullptr && !resolution->isEnabled() && resolution->getSelectedId() == 2
                        && exportPage->getSettings().width == 1920 && exportPage->getSettings().fps == 30,
                    "the export page keeps the default settings");
            require(activate != nullptr && activate->isVisible(), "and offers activation");
            activate->onClick();
            auto* panel = find<ActivationPanel>(editor);
            require(editor.isAwaitingActivation() && panel != nullptr && panel->isVisible()
                        && panel->getBounds() == editor.getLocalBounds(), "Activate... opens the activation screen over the editor");
            require(editor.getChildren().getLast() == panel, "nothing is drawn over it");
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
            require(editor.isAwaitingActivation(), "still a demo");
            panel->useLicenceText(good);
            require(panel->getStatus().contains("Activated") && Licence::licenceFile().existsAsFile(), "a good licence file activates");
            editor.timerCallback();
            require(!editor.isAwaitingActivation() && find<ActivationPanel>(editor) == nullptr, "the activation screen closes");
        }
        {
            // Forever after: read from disk, no server, no expiry; full exports.
            Licence::setLicenceDirectoryForTesting(scratch.getChildFile("licence"));
            require(Licence::isUnlocked() && Licence::installed()->licensee == "Jane Doe", "the kept licence is found again");
            VideoExporter::ExportSettings asked;
            asked.width = 3840;
            asked.height = 2160;
            asked.fps = 60;
            const auto used = DemoExport::limit(asked);
            require(!DemoExport::isDemo() && used.width == 3840 && used.fps == 60 && used.watermark.isEmpty(),
                    "activated: exports as asked, without the watermark");
            LyricVSTAudioProcessor processor;
            LyricVSTAudioProcessorEditor editor(processor);
            editor.setSize(1280, 820);
            editor.openExportPanel();
            auto* resolution = find<juce::ComboBox>(editor, [](juce::ComboBox& box) { return box.getTitle() == "Video resolution"; });
            auto* activate = find<juce::TextButton>(editor, [](juce::TextButton& b) { return b.getButtonText() == "Activate..."; });
            require(resolution != nullptr && resolution->isEnabled() && (activate == nullptr || !activate->isVisible()),
                    "activated: every export setting is free");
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
            editor.showActivation();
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
