# The Typing of the Dead 繁體注音選字版

> 本專案基於 [todi18n](https://github.com/todi18n/TODi18n)（The Typing of the Dead 的國際化原生移植），是加入繁體中文注音選字玩法的**非官方衍生版**。感謝 todi18n 作者與所有翻譯者（見 TRANSLATORS.md）的成果，沒有上游就沒有這個版本。
>
> This is an unofficial derivative of [todi18n](https://github.com/todi18n/TODi18n) that adds Traditional Chinese gameplay using your system Zhuyin IME with candidate selection. All credit for the native port goes to the upstream project.

## 玩法

殭屍頭上出現繁體中文詞彙（日常詞、成語、台灣諧音梗、迷因，3,000 詞以上），你用**系統輸入法**組字選字：

- 組字中不判定，**送出**的每個正確字打中一格，題目逐字消失（140ms 逐字命中節奏）。
- 選錯字算 MISS：該次送出中錯誤字之後的字全部作廢，要重打剩餘部分。
- RANK 從開始組字計時，含選字速度；MISS 另加罰秒。
- 任何能送出漢字的輸入法都能玩（微軟新注音實機驗證；新酷音、倉頡、嘸蝦米等原則上相容），個人詞庫與選字習慣完整保留。
- 同一章題目不重複；單字事件使用反應詞／動詞。

## 需要自備遊戲資料

本專案**不含任何遊戲資料**。需要美版 The Typing of the Dead 安裝資料（`Tod_e.exe` 與 `cam coli evt mot pol sound tex word` 八個資料夾），放在程式旁的 `game/` 或以參數指定。遊戲資產版權屬 Sega。

## 操作（PC 版）

- 16:9 預設（真寬螢幕），**F9** 切換 16:9／21:9／32:9／4:3，**F11** 全螢幕，**F8** 切換逐字命中節奏（50／90／140／200ms）。
- 選單與遊戲皆用鍵盤；組字時遊戲快捷鍵自動讓給輸入法，Esc 取消組字不退出。

## 網頁版

引擎可編譯為 WebAssembly 在瀏覽器執行（PC／Android／iOS／macOS），含 JS IME 橋接（Gboard 注音、↵=Enter、選單 ⌫=Esc、滑動選單）、Opus 聲音壓縮按需解碼、BGM 檔案到達自動補播。建置與部署說明見 `web/`（自備遊戲資料自行部署；公開部署請注意遊戲資料散布問題）。

## 授權與致謝

- 程式碼：MIT License（見 LICENSE），衍生自 todi18n，保留上游版權聲明。
- 第三方材料：見 THIRD_PARTY_NOTICES.txt；SDL 為 zlib 授權。
- The Typing of the Dead 與其遊戲資產屬 Sega，本專案為非官方粉絲作品。
- 字形圖集使用 Noto Sans CJK TC（OFL 授權）。
