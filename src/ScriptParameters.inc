// FFGL parameter indices start at 100 and determine the displayed order.
// The three shared controls use reserved slots. Script 0 seed entries are retired.
SCRIPT_PARAMETER(67, ScriptAmount, "Amount", 0, 200, 2) // DD Random / twitch
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 101", 0, 0, 0)
SCRIPT_PARAMETER(58, ScriptAmount, "Amount", 0, 200, 50) // DD Random / sliceVR
SCRIPT_PARAMETER(57, ScriptAmount, "Amount", 0, 200, 50) // DD Random / sliceVL
SCRIPT_PARAMETER(56, ScriptAmount, "Amount", 0, 200, 50) // DD Random / sliceHT
SCRIPT_PARAMETER(55, ScriptAmount, "Amount", 0, 200, 50) // DD Random / sliceHB
SCRIPT_PARAMETER(13, ScriptAmount, "Amount", -50, 50, -10) // DD Instant / horizontalZoom
SCRIPT_PARAMETER(14, ScriptSeed, "S14 Seed", 0, 65535, 1) // DD Instant / largestRandom
SCRIPT_PARAMETER(14, ScriptPercent, "Amount", 0, 100, 90) // DD Instant / largestRandom
SCRIPT_PARAMETER(15, ScriptThreshold, "Limit", 0, 100, 20) // DD Instant / maxZero
SCRIPT_PARAMETER(16, ScriptThreshold, "Limit", 0, 100, 20) // DD Instant / minZero
SCRIPT_PARAMETER(21, ScriptSeed, "S21 Seed", 0, 65535, 1) // DD Instant / randomiser
SCRIPT_PARAMETER(21, ScriptAmount, "Amount", 0, 100, 20) // DD Instant / randomiser
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 113", 0, 0, 0)
SCRIPT_PARAMETER(23, ScriptFeedback, "Feedback", 0, 100, 50) // DD Instant / ringBuffer
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 115", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 116", 0, 0, 0)
SCRIPT_PARAMETER(29, ScriptAmount, "Amount", -50, 50, -10) // DD Instant / verticalZoom
SCRIPT_PARAMETER(30, ScriptAmount, "Amount", -500, 500, 100) // DD Instant / zoomIn
SCRIPT_PARAMETER(31, ScriptAmount, "Amount", -500, 500, 100) // DD Instant / zoomInOut
SCRIPT_PARAMETER(1, ScriptLength, "Amount", 1, 120, 60) // Rolling motion-vector history in frames.
SCRIPT_PARAMETER(33, ScriptAmount, "Amount", -200, 200, 50) // DD Instant / zoomWhoops
SCRIPT_PARAMETER(74, ScriptAmount, "Amount", 0, 10, 10)
SCRIPT_PARAMETER(74, ScriptPercent, "Percent", 0, 100, 99) // DD Selective / MultiplySlowest
SCRIPT_PARAMETER(73, ScriptAmount, "Amount", 0, 10, 10)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 125", 0, 0, 0)
SCRIPT_PARAMETER(51, ScriptAmount, "Amount", 0, 200, 50) // DD Random / randomY
SCRIPT_PARAMETER(50, ScriptAmount, "Amount", 0, 200, 50) // DD Random / randomX
SCRIPT_PARAMETER(73, ScriptPercent, "Percent", 0, 100, 75) // DD Selective / MultiplyFastest
SCRIPT_PARAMETER(72, ScriptPercent, "Percent", 0, 100, 99) // DD Selective / BlurSlowest
SCRIPT_PARAMETER(71, ScriptPercent, "Percent", 0, 100, 75) // DD Selective / BlurFastest
SCRIPT_PARAMETER(37, ScriptAmount, "Amount", 0, 200, 100) // DD Random / displaceX
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 132", 0, 0, 0)
SCRIPT_PARAMETER(45, ScriptAmount, "Amount", 0, 50, 5) // DD Random / progDisplaceY
SCRIPT_PARAMETER(38, ScriptAmount, "Amount", 0, 200, 100) // DD Random / displaceY
SCRIPT_PARAMETER(38, ScriptDirection, "Direction", 0, 1, 1)
SCRIPT_PARAMETER(44, ScriptAmount, "Amount", 0, 50, 5) // DD Random / progDisplaceX
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 137", 0, 0, 0)
SCRIPT_PARAMETER(37, ScriptDirection, "Direction", 0, 1, 1)
SCRIPT_PARAMETER(47, ScriptSeed, "S47 Seed", 0, 65535, 1) // DD Random / progZoom
SCRIPT_PARAMETER(40, ScriptSeed, "S40 Seed", 0, 65535, 1) // DD Random / grav
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 141", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 142", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 143", 0, 0, 0)
SCRIPT_PARAMETER(41, ScriptSeed, "S41 Seed", 0, 65535, 1) // DD Random / invert
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 145", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 146", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 147", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 148", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 149", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 150", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 151", 0, 0, 0)
SCRIPT_PARAMETER(44, ScriptSeed, "S44 Seed", 0, 65535, 1) // DD Random / progDisplaceX
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 153", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 154", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 155", 0, 0, 0)
SCRIPT_PARAMETER(45, ScriptSeed, "S45 Seed", 0, 65535, 1) // DD Random / progDisplaceY
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 157", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 158", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 159", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 160", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 161", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 162", 0, 0, 0)
SCRIPT_PARAMETER(3, ScriptLength, "Length", 1, 60, 20) // DD Instant / AverageBastard
SCRIPT_PARAMETER(11, ScriptAmount, "Amount", 0, 10, 2)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 165", 0, 0, 0)
SCRIPT_PARAMETER(9, ScriptLength, "Length", 1, 120, 30) // DD Instant / delay
SCRIPT_PARAMETER(4, ScriptLength, "Length", 1, 60, 20) // DD Instant / AverageBastard2
SCRIPT_PARAMETER(23, ScriptLength, "Length", 1, 120, 10) // DD Instant / ringBuffer
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 169", 0, 0, 0)
SCRIPT_PARAMETER(27, ScriptLength, "Length", 1, 120, 20) // DD Instant / splitPhase
SCRIPT_PARAMETER(38, ScriptSeed, "S38 Seed", 0, 65535, 1) // DD Random / displaceY
SCRIPT_PARAMETER(50, ScriptSeed, "S50 Seed", 0, 65535, 1) // DD Random / randomX
SCRIPT_PARAMETER(37, ScriptSeed, "S37 Seed", 0, 65535, 1) // DD Random / displaceX
SCRIPT_PARAMETER(72, ScriptLength, "Length", 1, 120, 20) // DD Selective / BlurSlowest
SCRIPT_PARAMETER(51, ScriptSeed, "S51 Seed", 0, 65535, 1) // DD Random / randomY
SCRIPT_PARAMETER(71, ScriptLength, "Length", 1, 120, 20) // DD Selective / BlurFastest
SCRIPT_PARAMETER(35, ScriptSeed, "S35 Seed", 0, 65535, 1) // DD Random / antiGrav
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 178", 0, 0, 0)
SCRIPT_PARAMETER(0, ThresholdEnabled, "Latch", 0, 1, 1)
SCRIPT_PARAMETER(0, RandomThresh, "Latch Random", 0, 100, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 181", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 182", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 183", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 184", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 185", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 186", 0, 0, 0)
SCRIPT_PARAMETER(55, ScriptSeed, "S55 Seed", 0, 65535, 1) // DD Random / sliceHB
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 188", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 189", 0, 0, 0)
SCRIPT_PARAMETER(56, ScriptSeed, "S56 Seed", 0, 65535, 1) // DD Random / sliceHT
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 191", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 192", 0, 0, 0)
SCRIPT_PARAMETER(57, ScriptSeed, "S57 Seed", 0, 65535, 1) // DD Random / sliceVL
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 194", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 195", 0, 0, 0)
SCRIPT_PARAMETER(58, ScriptSeed, "S58 Seed", 0, 65535, 1) // DD Random / sliceVR
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 197", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 198", 0, 0, 0)
SCRIPT_PARAMETER(59, ScriptSeed, "S59 Seed", 0, 65535, 1) // DD Random / stop
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 200", 0, 0, 0)
SCRIPT_PARAMETER(60, ScriptSeed, "S60 Seed", 0, 65535, 1) // DD Random / stopX
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 202", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 203", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 204", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 205", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 206", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 207", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 208", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 209", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 210", 0, 0, 0)
SCRIPT_PARAMETER(63, ScriptSeed, "S63 Seed", 0, 65535, 1) // DD Random / stopY
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 212", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 213", 0, 0, 0)
SCRIPT_PARAMETER(64, ScriptSeed, "S64 Seed", 0, 65535, 1) // DD Random / swap
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 215", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 216", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 217", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 218", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 219", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 220", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 221", 0, 0, 0)
SCRIPT_PARAMETER(67, ScriptSeed, "S67 Seed", 0, 65535, 1) // DD Random / twitch
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 223", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 224", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 225", 0, 0, 0)
SCRIPT_PARAMETER(68, ScriptSeed, "S68 Seed", 0, 65535, 1) // DD Random / wave
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 227", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 228", 0, 0, 0)
SCRIPT_PARAMETER(69, ScriptSeed, "S69 Seed", 0, 65535, 1) // DD Random / wave2
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 230", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 231", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 232", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 233", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 234", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 235", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 236", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 237", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 238", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 239", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 240", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 241", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 242", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 243", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 244", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 245", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 246", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 247", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 248", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 249", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 250", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 251", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 252", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 253", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 254", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 255", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 256", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 257", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 258", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 259", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 260", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 261", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 262", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 263", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 264", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 265", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 266", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 267", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 268", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 269", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 270", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 271", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 272", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 273", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 274", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 275", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 276", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 277", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 278", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 279", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 280", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 281", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 282", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 283", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 284", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 285", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 286", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 287", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 288", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 289", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 290", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 291", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 292", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 293", 0, 0, 0)
SCRIPT_PARAMETER(0, RandomBurst, "Latch Burst", 1, 120, 10)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 295", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 296", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 297", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 298", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 299", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 300", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 301", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 302", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 303", 0, 0, 0)
SCRIPT_PARAMETER(0, ScriptSeed, "Reserved 304", 0, 0, 0)
