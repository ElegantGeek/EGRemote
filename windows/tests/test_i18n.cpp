#include "I18n.h"
#include <cstdio>
#include <cstdlib>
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

    std::printf("test_i18n: ALL %d CHECKS PASSED\n", g_checks);
    return 0;
}
