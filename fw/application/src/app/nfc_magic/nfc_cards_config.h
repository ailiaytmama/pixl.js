#ifndef NFC_CARDS_CONFIG_H
#define NFC_CARDS_CONFIG_H

/*
 * ===================== КАРТОЧКИ NFC-МАГИИ =====================
 * Правь прямо на GitHub с телефона — прошивка пересоберётся сама.
 *
 * Типы:
 *   NFC_URL     (подпись, ссылка)              — телефон откроет ссылку
 *   NFC_WIFI    (подпись, имя сети, пароль)    — телефон предложит подключиться к Wi-Fi
 *   NFC_CONTACT (подпись, имя, телефон)        — телефон предложит сохранить контакт
 *   NFC_APP     (подпись, имя пакета Android)  — телефон откроет приложение
 *   NFC_GEO     (подпись, "широта,долгота")    — откроет точку на карте
 *
 * Подписи: без заглавных Е Ж Й Х Ц Ш Щ Ъ Ы Ь Ю (их нет в шрифте), не длиннее ~14 букв.
 */

#define NFC_CARDS                                                                   \
    NFC_WIFI("Мой Wi-Fi", "Keenetic-9805", "cuAjoD8Q")                              \
    NFC_CONTACT("Визитка", "Илья", "+79773911095")                                  \
    NFC_URL("Телеграм", "https://t.me/LiterallySpectra")                            \
    NFC_URL("Инстаграм", "https://www.instagram.com/spectra_yeah")                  \
    NFC_URL("ТикТок", "https://www.tiktok.com/@literallyspectra")

/*
 * Адрес твоих страничек на GitHub Pages (рисунки, сообщения рулетки, сайт-пульт).
 */
#define NFC_PAGES_BASE "https://ailiaytmama.github.io/pixl.js/"

/*
 * ===================== NFC-РУЛЕТКА =====================
 * Каждый новый телефон получает случайный пункт (никогда не тот же, что предыдущий).
 *   ROULETTE_URL("ссылка")   — откроется ссылка
 *   ROULETTE_MSG("текст")    — откроется страничка с большим текстом
 */
#define NFC_ROULETTE                                                \
    ROULETTE_URL("https://youtu.be/dQw4w9WgXcQ")    /* рикролл */   \
    ROULETTE_URL("https://youtu.be/QH2-TGUlwu4")    /* Nyan Cat */  \
    ROULETTE_URL("https://youtu.be/2Z4m4lnjxkY")    /* Trololo */   \
    ROULETTE_URL("https://youtu.be/y6120QOlsfU")    /* Sandstorm */ \
    ROULETTE_URL("https://youtu.be/j9V78UbdzWI")    /* Coffin Dance */ \
    ROULETTE_URL("https://youtu.be/jofNR_WkoCE")    /* What does the fox say */ \
    ROULETTE_URL("https://youtu.be/9bZkp7q19f0")    /* Gangnam Style */ \
    ROULETTE_MSG("Ты проиграл. Да, в ту самую игру.")              \
    ROULETTE_MSG("Поздравляю! Ты — человек дня 🏆")                \
    ROULETTE_MSG("Телефон взломан. Шучу. Или нет 👁")               \
    ROULETTE_MSG("Сегодня тебе повезёт. Но не сейчас.")            \
    ROULETTE_MSG("Ты красавчик, просто напоминаю 😎")              \
    ROULETTE_MSG("Должен Спектре 100 рублей 💸")                    \
    ROULETTE_MSG("Беги. Он уже знает, что ты здесь.")

#endif
