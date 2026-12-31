#include "I18n.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

using namespace tv::i18n;

static int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

int main() {
    std::string err;
    if (!validateTables(&err)) {
        std::fprintf(stderr, "i18n table validation failed: %s\n", err.c_str());
        return 1;
    }
    CHECK(validateTables());

    const auto& opts = allOptions();
    CHECK(opts.size() == 10); // "system" + 8 languages
    CHECK(std::string(opts[0].code) == "system");
    CHECK(isSupportedLanguage("en"));
    CHECK(isSupportedLanguage("pt"));
    CHECK(!isSupportedLanguage("system"));

    const int keyCount = static_cast<int>(Key::Count);
    int languages = 0;
    for (const auto& opt : opts) {
        const std::string lang = opt.code;
        if (lang == "system") continue;
        ++languages;
        for (int k = 0; k < keyCount; ++k) {
            const std::string text = toUtf8(tr(lang, static_cast<Key>(k)));
            CHECK(!text.empty());
            CHECK(text.find('\\') == std::string::npos); // no literal "\0" leftovers
            CHECK(text.find("\\0") == std::string::npos);
        }
    }
    CHECK(languages == 9);
    CHECK(keyCount == 138);

    // Placeholder tokens ({name}, {n}, {error}, ...) must match across every language so
    // format() can never silently drop a substitution.
    auto placeholderTokens = [](const std::string& text) {
        std::map<std::string, int> tokens;
        size_t pos = 0;
        while ((pos = text.find('{', pos)) != std::string::npos) {
            const size_t end = text.find('}', pos + 1);
            if (end == std::string::npos) break;
            ++tokens[text.substr(pos, end - pos + 1)];
            pos = end + 1;
        }
        return tokens;
    };
    for (int k = 0; k < keyCount; ++k) {
        const auto expected = placeholderTokens(toUtf8(tr("en", static_cast<Key>(k))));
        for (const auto& opt : opts) {
            if (std::string(opt.code) == "system") continue;
            const auto actual = placeholderTokens(toUtf8(tr(opt.code, static_cast<Key>(k))));
            if (actual != expected) {
                std::fprintf(stderr, "placeholder mismatch for key %d lang %s\n", k, opt.code);
                return 1;
            }
        }
    }
    CHECK(format(L"Graphics: {name}", L"{name}", L"NVIDIA RTX") == L"Graphics: NVIDIA RTX");
    CHECK(format(L"{name} / {name}", L"{name}", L"X") == L"X / X");
    CHECK(format(L"no token", L"{name}", L"X") == L"no token");
    CHECK(format(L"v={name}", L"{name}", L"{name}") == L"v={name}");
    CHECK(format(L"a{error}b", L"{error}", L"") == L"ab");
    CHECK(format(L"", L"{name}", L"X") == L"");
    CHECK(toUtf8(tr("zh-Hans", Key::StatusReady)) == "就绪");
    CHECK(toUtf8(tr("en", Key::StatusReady)) == "Ready");
    CHECK(toUtf8(tr("zh-Hans", Key::TotpVerifyButton)) == "验证");
    CHECK(toUtf8(tr("en", Key::TotpVerifyButton)) == "Verify");
    CHECK(toUtf8(tr("zh-Hans", Key::TotpVerifyHint)) ==
          "打开验证器 App 扫码或点「复制链接」添加，再输入其中的 6 位动态码完成验证。");
    CHECK(toUtf8(tr("zh-Hans", Key::TotpShowButton)) == "显示绑定二维码");
    CHECK(toUtf8(tr("zh-Hans", Key::TotpShowButtonHint)) ==
          "扫码或复制链接添加后，输入 6 位动态码验证即可完成绑定。");
    CHECK(toUtf8(tr("en", Key::TotpShowButton)) == "Show Pairing QR Code");
    CHECK(toUtf8(tr("zh-Hans", Key::TotpVerifyServerFailed)) == "验证失败，请检查主机服务后重试。");
    CHECK(toUtf8(tr("zh-Hans", Key::GuideTitle)) == "初始设置引导");
    CHECK(toUtf8(tr("en", Key::GuideFinishBtn)) == "Done");
    CHECK(toUtf8(tr("zh-Hans", Key::GuideSkipBtn)) == "暂不安装");
    CHECK(toUtf8(tr("zh-Hans", Key::InstDoneGuideHint)).find("初始设置引导") != std::string::npos);
    CHECK(toUtf8(tr("zh-Hans", Key::GuideFinishBtn)) == "完成");
    CHECK(toUtf8(tr("zh-Hans", Key::InstEnvVddInstalled)) == "虚拟显示器：已安装");
    CHECK(toUtf8(tr("en", Key::InstEnvVddDisabled)) == "Virtual display: installed but disabled");
    CHECK(toUtf8(tr("zh-Hans", Key::GuideGpuOkFmt)) == "正常 — {name}");
    CHECK(toUtf8(tr("en", Key::GuideGpuOkFmt)) == "Working properly — {name}");
    CHECK(toUtf8(tr("de", Key::GuideGpuOkFmt)).find("{name}") != std::string::npos);

    std::printf("test_i18n: ALL %d CHECKS PASSED\n", g_checks);
    return 0;
}
