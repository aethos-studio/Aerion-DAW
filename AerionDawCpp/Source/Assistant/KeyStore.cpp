// The system headers come first, and without JuceHeader.h: its "using namespace
// juce" clashes with names in Apple's.
#if defined (_WIN32)
 #define NOMINMAX
 #define WIN32_LEAN_AND_MEAN
 #include <windows.h>
 #include <wincred.h>
#elif defined (__APPLE__)
 #include <Security/Security.h>
#endif

#include "KeyStore.h"

namespace Aerion::Assistant
{
   #if JUCE_WINDOWS
    struct SystemKeyStore : KeyStore
    {
        static juce::String target (const juce::String& name)   { return "Aerion DAW assistant/" + name; }

        bool save (const juce::String& name, const juce::String& key) override
        {
            const auto where = target (name);
            CREDENTIALW c {};
            c.Type = CRED_TYPE_GENERIC;
            c.TargetName = const_cast<LPWSTR> (where.toWideCharPointer());
            c.CredentialBlobSize = (DWORD) key.getNumBytesAsUTF8();
            c.CredentialBlob = reinterpret_cast<LPBYTE> (const_cast<char*> (key.toRawUTF8()));
            c.Persist = CRED_PERSIST_LOCAL_MACHINE;   // this user on this computer
            return CredWriteW (&c, 0) != FALSE;
        }

        juce::String load (const juce::String& name) override
        {
            PCREDENTIALW c = nullptr;
            if (! CredReadW (target (name).toWideCharPointer(), CRED_TYPE_GENERIC, 0, &c))
                return {};
            const auto key = juce::String::fromUTF8 (reinterpret_cast<const char*> (c->CredentialBlob), (int) c->CredentialBlobSize);
            CredFree (c);
            return key;
        }

        void remove (const juce::String& name) override
        {
            CredDeleteW (target (name).toWideCharPointer(), CRED_TYPE_GENERIC, 0);
        }
    };
   #elif JUCE_MAC
    struct SystemKeyStore : KeyStore
    {
        /** The Keychain item for `name`; released by the caller. */
        static CFMutableDictionaryRef item (const juce::String& name)
        {
            auto d = CFDictionaryCreateMutable (nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
            auto account = name.toCFString();
            CFDictionarySetValue (d, kSecClass, kSecClassGenericPassword);
            CFDictionarySetValue (d, kSecAttrService, CFSTR ("Aerion DAW assistant"));
            CFDictionarySetValue (d, kSecAttrAccount, account);
            CFRelease (account);
            return d;
        }

        bool save (const juce::String& name, const juce::String& key) override
        {
            remove (name);
            auto d = item (name);
            auto data = CFDataCreate (nullptr, reinterpret_cast<const UInt8*> (key.toRawUTF8()), (CFIndex) key.getNumBytesAsUTF8());
            CFDictionarySetValue (d, kSecValueData, data);
            const auto status = SecItemAdd (d, nullptr);
            CFRelease (data);
            CFRelease (d);
            return status == errSecSuccess;
        }

        juce::String load (const juce::String& name) override
        {
            auto d = item (name);
            CFDictionarySetValue (d, kSecReturnData, kCFBooleanTrue);
            CFDictionarySetValue (d, kSecMatchLimit, kSecMatchLimitOne);
            CFTypeRef found = nullptr;
            const auto status = SecItemCopyMatching (d, &found);
            CFRelease (d);
            if (status != errSecSuccess || found == nullptr)
                return {};
            auto data = static_cast<CFDataRef> (found);
            const auto key = juce::String::fromUTF8 (reinterpret_cast<const char*> (CFDataGetBytePtr (data)), (int) CFDataGetLength (data));
            CFRelease (found);
            return key;
        }

        void remove (const juce::String& name) override
        {
            auto d = item (name);
            SecItemDelete (d);
            CFRelease (d);
        }
    };
   #else
    using SystemKeyStore = MemoryKeyStore;
   #endif

    std::unique_ptr<KeyStore> systemKeyStore()   { return std::make_unique<SystemKeyStore>(); }
}
