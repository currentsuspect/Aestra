// © 2026 Aestra Studios — All Rights Reserved. Licensed for personal & educational use only.
// Glyphs more than one part of the app draws, so each has one drawing. currentColor: the caller tints them.
#pragma once

namespace AestraUI::Glyphs {

/// Favourites: a heart, filled when it is one.
inline constexpr const char* kHeart =
    R"(<svg viewBox="0 0 24 24" fill="currentColor"><path d="M12 20.6C5.4 15.4 2.4 12.2 2.4 8.4C2.4 5.5 4.6 3.4 7.3 3.4C9.2 3.4 10.9 4.4 12 6C13.1 4.4 14.8 3.4 16.7 3.4C19.4 3.4 21.6 5.5 21.6 8.4C21.6 12.2 18.6 15.4 12 20.6Z"/></svg>)";
/// The same heart, empty: not a favourite yet.
inline constexpr const char* kHeartLine =
    R"(<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linejoin="round"><path d="M12 19.4C6.2 14.8 3.4 11.9 3.4 8.4C3.4 6.1 5.1 4.4 7.3 4.4C9.2 4.4 10.9 5.6 12 7.6C13.1 5.6 14.8 4.4 16.7 4.4C18.9 4.4 20.6 6.1 20.6 8.4C20.6 11.9 17.8 14.8 12 19.4Z"/></svg>)";
/// The Aestra mark, the paths of AestraAssets/brand/aestra-mark.svg: an Aestra project.
inline constexpr const char* kAestraMark =
    R"(<svg viewBox="-34 0 1000 1000" fill="currentColor"><path d="M464 1C459.5 3 459.5 3 446.5 36C440.5 50.5 415 114.5 390 177.5C324.5 342.5 321.5 349.5 320.5 351.5C318 355.5 321 355 268 361.5C244 364 200.5 369.5 171 373C141.5 376.5 93.5 382.5 64 386C-2 394 -0.5 393.5 0.5 403C1 408 -2 406 47.5 432.5C55 436.5 83.5 452 111 466.5C138 481 163.5 494.5 167.5 497C171.5 499 190.5 509 210.5 519.5C256 544 253.5 542.5 254.5 546.5C254.5 548.5 255 547.5 203 663C175.5 723.5 133 818.5 107.5 874C82.5 929.5 61.5 976.5 61 978C59 983.5 60.5 988 64.5 990C70.5 993 70.5 993 105.5 961C118 949.5 145.5 924.5 154.5 916.5C159 912 166 906 170 902C192 882 240 839 269.5 813C457.5 645.5 528.5 597 706 512C730.5 500 812.5 461.5 820 458.5C822 457.5 856 441.5 898.5 422C913.5 415 926.5 408.5 927.5 408C934 403 932 394 924 392C922.5 391.5 894.5 388.5 766.5 373C591 352.5 613.5 356.5 609.5 346.5C607.5 341.5 562.5 227.5 508 90C490.5 46 476 8.5 475 7C472.5 2 468.5 -0.5 464 1Z)"
    R"(M666 597.5C662 599.5 543.5 679.5 541 681.5C533 689 533 689 571.5 726.5C588.5 743.5 609.5 763.5 617.5 771.5C625.5 779.5 647.5 801 666.5 819.5C685 838 712 864.5 725.5 877.5C833 983 847.5 997.5 850 998C856.5 1001.5 863.5 996.5 862 989C861.5 987.5 848 957.5 830 920C665.5 571 679.5 600.5 677 598.5C674 595.5 670 595 666 597.5Z"/></svg>)";

} // namespace AestraUI::Glyphs
