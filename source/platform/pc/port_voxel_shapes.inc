// The buildings of the game's outdoor maps, for the 3D field (port_voxel.c, "the buildings"). Written by hand from
// the pictures: only where each one stands and folds, none of the game's data.
//
// A map: the key of its collision map (tools/native/voxel_keys.py prints them), then one box a line:
//   x0 x1 top foot  eave  [options]
// columns x0..x1-1 and rows top..foot-1 of the map's picture. The facade is the rows from the eave to the foot, the
// roof the rows above it. eave: one row, or points x:row from left to right (a gable: three, an arc: more). None: it
// has no roof (a card: a sign, a post).
//   on=H      stands on or before the box above it in the list, its foot H pixels over the ground (0: on the ground)
//   pitch=P   the roof rises P pixels per 100 rows going back
//   sides=S   the side walls it has: 0 none, 1 left, 2 right (3 both, the default)
//   wall=X    the picture column the side walls repeat (the left one's; the right one's mirrored)
//   cut       only the art under the eave line is the box's, and it has no roof (a billboard with an outline)
//   floor     its art is also the floor layer's (a ceiling drawn there)
//   lies      no box: this art is painted on the ground
//   gone      no box: this art is not drawn, the ground shows (the end of a wall that would stand past its corner)
//   ends      its art stops at the map's top edge and so does the box (else it goes on back to that edge)
//   paved     no box: the ground here is the tiles' above it (a yard drawn on under its building, seen behind it)
//   fill      ... and the box it is cut from closes over it (a line of the ground's drawn on a wall's tiles)
//   turns     the Hop Marts' sign that turns on its post, 32x30 with all its poses (own_turning)
// A first line "rock": walls drawn on two layers (a corridor, a cave), all of them one level. "cave": the same, of
// natural rock: where a wall steps back, the step's side is drawn. "rock whole": natural rock without those sides. In
// both, the walls along the map's edges stand too, with their ragged outline. "level": the map's cliffs are one level.
// A line "walls=H" after it (or first): a room's walls are H pixels high (what is drawn above is on top of them, a
// ceiling); 0: this map is no room, its edges lie. Without it the back wall is measured and the others are as high.
// "walls=H face=X": the side walls' faces repeat the back wall's column X (else its plainest one).
// "edge": the floor goes on 6 pixels past the sides (black showed there between a side wall's top and the things by it).
static const struct {
    uint32_t key;
    const char *boxes;
} kVoxelMaps[] = {
    {0xE4ED018E, // 0 Riverview City
     "10 134 0 95 32\n"                                  // the shuttered shop
     "256 432 0 88 34\n"                                 // the research centre and the museum
     "264 304 0 24 11 on=54\n"
     "388 428 0 24 11 on=54\n"
     "280 312 48 93 48 on=0\n"
     "376 408 48 93 48 on=0\n"
     "264 272 84 96 on=0\n"
     "320 336 84 96 on=0\n"
     "352 368 84 96 on=0\n"
     "416 424 84 96 on=0\n"
     "144 256 98 184 129 wall=175\n"                              // the school
     "177 223 129 192 137 on=0 wall=175\n"
     "177 223 168 200 178 on=0 wall=175\n"
     "177 180 197 200 lies\n"
     "184 216 198 200 lies\n"
     "220 223 197 200 lies\n"
     "144 168 180 192 on=0\n"
     "232 256 180 192 on=0\n"
     "136 144 120 169 gone\n"                            // (its yard's walls end at its front)
     "256 264 120 169 gone\n"
     "136 264 128 153 paved\n"
     "136 144 169 224 209\n"
     "256 264 169 224 209\n"
     "143 144 169 200 lies fill\n"
     "256 257 169 200 lies fill\n"
     "144 172 202 223 208\n"
     "228 256 202 223 208\n"
     "172 184 200 224 209\n"
     "216 228 200 224 209\n"
     "336 400 127 192 150\n"                             // the Hop Mart
     "388 397 143 197 on=0\n"
     "376 408 120 150 on=47 turns\n"
     "48 112 223 288 48:260 71:249 88:249 112:260\n"     // Ikki's house
     "52 60 278 292 on=0\n"
     "95 107 225 243 238 on=33\n"
     "288 352 239 304 288:275 292:271 298:268 306:265 320:264 334:265 342:268 348:271 352:275\n" // Erika's
     "333 347 236 258 250 on=38\n"
     "64 128 336 400 369\n"                              // the Screws', a gap between the walls
     "128 192 336 400 369\n"
     "192 256 336 400 369\n"
     "68 78 390 404 on=0\n"
     "132 140 390 405 on=0\n"
     "352 400 328 400 352:359 360:351 392:351 400:359\n" // the red roof
     "387 397 389 403 on=0\n"
     "400 414 342 398 400:367 414:374\n"
     "400 416 388 400 on=0\n"
     "16 112 416 448\n"                                  // the trees along the bottom
     "120 137 416 448\n"
     "327 360 416 448\n"
     "367 416 416 448\n"},
    {0xF7CD2D8B, // 85 Medaropolis Area 1
     "40 128 0 88 41\n" // the Troop base
     "128 184 0 80 25\n"
     "144 176 0 20 7 on=55\n"
     "130 143 73 88 on=0\n"
     "161 175 73 88 on=0\n"
     "40 64 88 111 94\n"
     "81 144 88 111 94\n"
     "161 184 88 111 94\n"
     "32 40 8 111 94 wall=33\n"
     "25 38 80 116 on=0\n"
     "55 64 97 117 on=0\n"
     "184 192 8 111 94 wall=185\n"
     "186 200 80 116 on=0\n"
     "17 57 133 144\n" // the green shops
     "151 192 133 144\n"
     "57 151 133 136\n"
     "16 192 144 224 188\n"
     "57 151 136 187 168 on=36\n"
     "157 186 145 184 168 on=36\n"
     "17 31 192 228 on=0\n"
     "186 200 192 228 on=0\n"
     "66 79 219 228 on=0\n"
     "48 64 205 220 lies\n"
     "33 64 251 332 276\n" // the glass building
     "144 176 251 332 276\n"
     "64 144 238 348 291\n"
     "53 96 348 367 353\n"
     "112 155 348 367 353\n"
     "112 128 351 362 on=0\n"
     "48 53 331 367 353\n"
     "155 160 331 367 353\n"
     "33 48 331 351 335\n"
     "25 38 320 356 on=0\n"
     "160 176 331 351 335\n"
     "171 185 320 356 on=0\n"
     "241 304 0 96 40 wall=250\n" // the tan offices
     "233 246 64 100 on=0\n"
     "304 320 16 94 64\n"
     "320 352 30 96 72\n"
     "248 328 140 208 150\n" // the snack bar
     "248 286 202 216 206\n"
     "306 328 202 216 206\n"
     "240 248 150 216 206\n"
     "233 246 192 228 on=0\n"
     "248 280 212 224 on=0\n"
     "328 336 150 216 206\n"
     "320 336 212 224 on=0\n"
     "304 320 208 229 on=0\n"
     "241 336 246 271\n" // the offices with the bay windows
     "241 336 271 347 303\n"
     "271 288 270 347 287 on=0\n"
     "248 264 264 294 281 on=44\n"
     "296 325 256 292 280 on=44\n"
     "272 288 336 348 lies\n"
     "241 272 344 367 362\n"
     "233 246 336 372 on=0\n"
     "288 336 350 367 362\n"
     "288 303 353 371 on=0\n"
     "352 361 0 128 lies\n"
     "390 400 0 128 lies\n"},
    {0xDF16AE8D, // 95 Medaropolis Area 2
     "0 64 0 112 28\n" // the green flats
     "48 64 97 114 on=0\n"
     "32 48 107 116 lies\n"
     "0 16 80 224 128 on=0\n"
     "64 128 0 46 ends\n" // the olive building behind the trees
     "64 112 30 56 on=0\n"
     "112 176 16 128 112:36 133:36 134:47 176:47\n" // the orange offices
     "153 173 18 46 32 on=81\n"
     "97 129 91 172 126 on=0\n"
     "129 160 91 180 134 on=0\n"
     "120 152 81 117 104 on=46\n"
     "97 113 160 178 on=0\n"
     "49 192 200 304 254\n" // the Medalink institute
     "64 176 254 320 270 on=0\n"
     "57 183 198 240 224 on=50\n"
     "96 144 335 352 lies\n"
     "100 140 305 344 on=0\n"
     "33 48 208 352 348\n"
     "48 80 334 352 348\n"
     "160 193 334 352 348\n"
     "193 208 208 352 348\n"
     "0 32 336 400 384\n"
     "0 24 336 374 362 on=16\n"
     "240 288 200 304 232\n" // the pale green flats
     "288 352 200 320 248\n"
     "248 265 200 231 209 on=72\n"
     "300 338 200 236 222 on=72\n"
     "320 336 305 322 on=0\n"
     "304 320 316 324 lies\n"
     "233 246 284 336 on=0\n"
     "241 257 298 336 328 on=0\n"
     "241 304 336 354 350\n"
     "336 352 318 354 350\n"
     "320 336 336 354 350\n"
     "350 400 0 104 88 ends\n" // the station
     "177 192 33 48 44\n"
     "186 200 20 51 on=0\n"
     "177 192 49 80 71\n"
     "177 192 81 96 92\n"
     "177 192 97 128 119\n"
     "186 200 100 136 on=0\n"
     "1 16 225 254 246\n"
     "11 24 196 228 on=0\n"
     "1 16 256 272 268\n"
     "1 16 273 304 295\n"
     "11 24 268 304 on=0\n"
     "1 16 304 320 316\n"
     "225 240 33 64 57\n"
     "219 234 36 66 on=0\n"
     "225 240 65 96 89\n"
     "225 240 97 128 121\n"
     "219 234 100 136 on=0\n"
     "81 176 384 400 lies\n"
     "264 312 391 400 lies\n"
     "233 246 188 200 on=30\n"},
    {0xCD0A3BD4, // 101 Medaropolis Area 3
     "17 81 0 80 50\n" // the cyan roof
     "18 32 94 111 104\n"
     "49 80 94 111 104\n"
     "9 17 0 128 117\n"
     "81 89 0 128 117\n"
     "17 33 108 128 114\n"
     "49 65 108 128 114\n"
     "65 81 112 128 117\n"
     "9 25 122 133 on=0\n"
     "65 89 122 133 on=0\n"
     "160 240 0 80 160:20 184:32 215:32 240:20\n" // the private school
     "184 216 56 88 64 on=0\n"
     "128 160 0 94 128:55 144:62 160:55\n"
     "136 152 24 56 43 on=36\n"
     "136 152 0 15 11 on=36\n"
     "240 272 0 94 240:55 256:62 272:55\n"
     "248 264 24 56 43 on=36\n"
     "248 264 0 15 11 on=36\n"
     "120 128 0 128 115\n"
     "272 280 0 128 115\n"
     "128 177 108 130 115\n"
     "224 272 108 130 115\n"
     "177 193 104 128 112\n"
     "208 224 104 128 112\n"
     "320 400 0 88 320:67 345:54 375:54 400:67\n" // the gold house
     "320 336 81 97 on=0\n"
     "336 345 88 97 on=0\n"
     "384 400 81 97 on=0\n"
     "376 384 88 97 on=0\n"
     "352 368 90 112 lies\n"
     "304 317 0 105 100\n"
     "403 417 0 105 100\n"
     "317 345 96 105 100\n"
     "376 403 96 105 100\n"
     "312 345 106 117 on=0\n"
     "376 408 106 117 on=0\n"
     "344 352 92 114 on=0\n"
     "368 376 92 114 on=0\n"
     "80 143 131 207 80:161 143:183\n" // the slanted red roof
     "73 80 148 240 229\n"
     "145 153 148 240 229\n"
     "80 97 224 240 229\n"
     "97 113 225 240 230\n"
     "129 145 224 240 229\n"
     "256 320 136 207 184 floor\n" // the orange roof
     "272 288 204 240 lies\n"
     "248 253 150 240 230\n"
     "324 329 150 240 230\n"
     "253 272 224 240 230\n"
     "288 324 224 240 230\n"
     "344 424 136 207 171\n" // the Hop Mart
     "406 411 160 208 on=0\n"
     "392 424 136 166 on=42 turns\n"
     "351 364 196 223 on=0\n"
     "401 417 206 224 on=0\n"
     "344 350 200 236 229\n"
     "418 424 200 236 229\n"
     "344 360 224 238 on=0\n"
     "400 416 224 238 on=0\n"
     "65 144 256 318 290\n" // the glass front
     "108 138 248 283 272 on=28\n"
     "66 96 319 335 328 on=0\n"
     "112 143 319 335 328 on=0\n"
     "57 62 268 350 341\n"
     "147 152 268 350 341\n"
     "62 80 336 350 341\n"
     "128 147 336 350 341\n"
     "80 96 334 356 343\n"
     "112 128 334 356 343\n"
     "57 80 348 360 on=0\n"
     "128 152 348 360 on=0\n"
     "273 352 248 320 273:296 278:294 284:284 292:276 302:269 314:266 326:269 336:276 344:284 351:294\n" // the pink vault
     "270 304 320 331 328\n"
     "322 355 320 331 328\n"
     "265 270 267 352 335\n"
     "355 360 267 352 335\n"
     "270 296 330 352 335\n"
     "329 355 330 352 335\n"
     "296 304 328 355 334\n"
     "320 329 328 355 334\n"
     "265 296 346 358 on=0\n"
     "329 360 346 358 on=0\n"
     "416 448 240 322 296\n" // the house at the edge
     "409 416 256 351 342\n"
     "416 448 336 351 342\n"
     "409 433 349 360 on=0\n"},
    {0x4AF4433F, // 128 Medaropolis Area 4
     "16 96 0 96 0\n" // the white tower
     "32 80 0 112 10 on=0\n"
     "0 32 40 144 79 on=0\n"
     "15 30 42 72 57 on=65\n"
     "48 64 111 116 lies\n"
     "26 39 112 148 on=0\n"
     "0 16 134 160 on=0\n"
     "96 176 38 48\n" // the green flats
     "96 176 48 130 84\n"
     "136 168 41 77 65 on=46\n"
     "104 121 49 76 63 on=46\n"
     "96 168 122 133 on=0\n"
     "168 184 96 132 on=0\n"
     "176 192 142 176 173\n"
     "160 176 158 176 173\n"
     "16 80 190 202\n" // the green and purple building
     "64 80 202 286 64:238 80:230\n"
     "0 64 202 304 0:249 55:249 64:240\n"
     "40 72 193 229 217 on=55\n"
     "0 17 209 240 225 on=55\n"
     "32 48 302 308 lies\n"
     "1 16 305 336 328 on=0\n"
     "96 113 184 271 228\n" // the yellow roof
     "113 160 183 287 244\n"
     "160 176 217 248 240\n"
     "160 176 249 280 273\n"
     "154 168 257 292 on=0\n"
     "0 32 334 349 345\n"
     "48 112 334 352 348\n"
     "112 128 318 352 348\n"
     "144 160 318 352 348\n"
     "160 192 334 352 348\n"
     "0 80 348 400 387\n"
     "120 184 393 400 lies\n"
     "200 280 384 400 lies\n"
     "225 240 16 96 lies\n" // the diner
     "320 336 16 96 lies\n"
     "240 320 83 96 lies\n"
     "240 320 4 83 40\n"
     "265 295 22 58 on=25\n"
     "288 304 72 88 on=0\n"
     "352 432 0 96 3\n" // the violet tower
     "368 416 0 111 17 on=0\n"
     "376 392 0 14 8 on=94\n"
     "384 400 108 120 lies\n"
     "336 352 97 128 120\n"
     "352 368 126 176 172\n"
     "288 352 158 176 172\n"
     "225 272 158 176 172\n"
     "417 432 129 176 169\n"
     "217 230 144 180 on=0\n"
     "360 374 144 180 on=0\n"
     "409 422 144 180 on=0\n"
     "240 416 188 272 223\n" // the Medabot company
     "256 400 222 288 239 on=0\n"
     "288 368 240 304 288:244 296:255 360:255 368:244 on=0\n"
     "297 359 218 248 239 on=49\n"
     "304 352 177 224 on=61\n"
     "248 272 192 216 208 on=49\n"
     "384 408 192 216 208 on=49\n"
     "288 304 197 213 209 on=49\n"
     "352 368 197 213 209 on=49\n"
     "272 288 213 229 225 on=49\n"
     "368 384 213 229 225 on=49\n"
     "336 352 294 311 on=0\n"
     "240 288 288 308 304\n"
     "368 416 288 308 304\n"
     "233 246 240 276 on=0\n"
     "409 423 240 276 on=0\n"
     "229 255 334 352 344\n"
     "217 230 320 356 on=0\n"
     "400 448 296 400 338\n"
     "421 440 297 328 314 on=62\n"},
    {0xA4A68BE9, // 57 Medabot Island - Main square
     "walls=0\n"
     "17 112 36 111 83\n" // the Troop base
     "25 56 32 72 56 on=28\n"
     "23 33 96 117 on=0\n"
     "33 112 181 271 234\n" // the diner
     "57 87 208 246 on=25\n"
     "61 83 246 275 on=0\n"
     "84 100 254 276 on=0\n"
     "368 448 43 113 84\n" // the stall
     "400 416 92 112 on=0 floor\n" // its door, on the floor layer
     "384 464 232 320 279\n" // the Hop Mart
     "452 463 272 326 on=0\n"
     "440 472 248 278 on=48 turns\n"
     "388 398 313 324 on=0\n"
     "208 257 156 208 199\n" // the fountain
     "225 241 145 181 on=5\n"
     "208 258 322 362\n"}, // the board
    {0x82BFA7A0, // 46 Medabot Island - Right side
     "74 201 24 128 102\n" // the haunted house
     "74 201 40 102 74:66 81:55 88:56 91:62 95:57 101:62 106:51 114:44 122:41 131:44 138:51 143:60 150:62 156:54 164:62 176:63 181:56 185:55 193:55 197:64 201:66 cut on=26\n"
     "137 151 120 134 on=0\n"
     "104 217 232 337 280\n"}, // the arcade
    {0x924EB606, // 62 Medabot Island - Left square
     "57 184 60 128 82\n" // the theatre
     "61 180 16 78 64 on=46\n"
     "70 91 8 31 24 on=60\n"
     "150 171 8 31 24 on=60\n"
     "121 137 113 130 on=0\n"
     "70 170 232 337 284\n" // the MedaCoaster
     "80 126 275 284 on=53\n"
     "122 137 325 341 on=0\n"},
    {0xD1BD3D08, // 31 Riverview City Docks
     "edge\n"
     "41 104 32 82 62\n" // the storehouses
     "152 216 16 64 152:45 166:41 202:41 216:45\n"
     "82 112 92 155\n"}, // the flag
    {0xC5708476, // 188 Riverview City - Docks with the submarine
     "edge\n"
     "41 104 32 82 62\n" // the storehouses
     "152 216 16 64 152:45 166:41 202:41 216:45\n"
     "82 112 92 155\n" // the flag
     "0 240 176 240 lies\n"}, // the water and the submarine
    {0x5EFD5DCD, // 34 Mt. Odoro - Left side
     "96 160 108 160 140\n" // the Troop base
     "100 109 144 165 on=0\n"
     "145 157 110 128 117 on=20\n"
     "80 97 16 36 16 sides=0\n" // the cliffs' faces; the land over them lies
     "48 83 64 84 64 sides=0\n"
     "15 49 80 92 80 sides=0\n"
     "64 83 224 244 224 sides=0\n"
     "15 65 240 260 240 sides=0\n"
     "32 68 320 340 320 sides=0\n"
     "32 49 384 404 384 sides=0\n"
     "222 260 273 289 280 sides=0\n" // two logs
     "270 307 304 321 312 sides=0\n"
     "328 384 156 188 lies\n" // the bridges
     "328 384 284 316 lies\n"
     "0 82 0 64 lies\n"
     "0 48 64 80 lies\n"
     "0 18 80 200 lies\n"
     "0 32 184 200 lies\n"
     "0 84 200 224 lies\n"
     "0 64 224 240 lies\n"
     "0 15 240 276 lies\n"
     "15 32 260 276 lies\n"
     "0 48 276 320 lies\n"
     "48 68 290 320 lies\n"
     "0 32 320 418 lies\n"
     "32 50 344 384 lies\n"
     "32 49 404 408 lies\n"},
    {0xD6CA480E, // 40 Mt. Odoro - Outside old woman's house
     "32 96 60 115 98\n"},
    {0x40075E5F, // 67 Medabot Island - Medacoaster
     "121 169 16 80 49\n" // the booths
     "423 472 160 224 193\n"
     "208 288 311 376 342\n" // the station
     "200 208 320 344 on=32\n"
     "288 296 320 344 on=32\n"},
    {0x4FFD3AE8, // 68 Medabot Island - Castle
     "48 192 0 105 0\n" // the castle's front
     "16 96 215 224 lies\n" // the foot of the wall by the gate, the rest of it is on the floor layer
     "144 224 215 224 lies\n"},
    {0x6C68EE2F, // 151 Kodine Kingdom
     "walls=0\n"
     "176 192 0 80 41\n" // the temple
     "304 320 0 80 41\n"
     "240 256 77 104 lies\n"
     "192 304 0 96 192:46 248:24 304:46\n"
     "64 129 88 144 114\n" // the houses
     "32 97 172 224 201\n"
     "368 433 88 144 114\n"
     "400 432 84 104 on=34\n"
     "399 465 171 224 199\n" // the pillars
     "224 240 93 130 102\n"
     "256 272 93 130 102\n"
     "176 192 108 145 117\n"
     "304 320 108 145 117\n"
     "160 176 140 177 149\n"
     "320 336 140 177 149\n"
     "176 192 172 209 181\n"
     "304 320 172 209 181\n"},
    {0x4E319B17, // 166 Fort Fiyun - Entrance
     "160 288 104 176 151 floor\n"}, // the hangar, its door on the floor layer
    {0xE8E53F7D, // 173 Ninja Park - Main Area
     "30 99 24 96 30:69 56:56 74:56 99:69\n" // the houses
     "80 101 88 118 on=0\n"
     "30 99 160 225 30:205 58:193 72:193 99:205\n"
     "301 370 32 97 81\n"
     "303 369 168 225 201\n"
     "352 368 120 168 152 sides=0\n" // two trees, one behind the other
     "60 132 280 338 317\n"
     "101 124 318 340 on=0\n"
     "271 336 280 338 315\n"
     "271 289 318 341 on=0\n"
     "304 336 333 346 on=0\n"
     "137 264 24 112 89\n" // the ninja's hall and its walls
     "161 175 105 129 on=0\n"
     "174 228 90 128 106 on=0\n"
     "225 240 105 129 on=0\n"
     "127 137 26 168 152\n"
     "263 273 26 168 152\n"
     "137 184 141 168 152\n"
     "218 263 141 168 152\n"
     "184 218 139 168 153\n"
     "10 176 374 400 385\n" // the gate
     "224 392 374 400 385\n"
     "153 168 344 408 on=0\n"
     "233 248 344 408 on=0\n"
     "143 256 316 352 344 on=48\n"
     "176 224 312 360 on=44\n"},
    {0x4FFC34AC, // 162 Submarine sea
     "level\n"
     "0 352 472 512 lies\n" // the shore below: only its top shows
     "352 448 487 512 lies\n"
     "352 448 184 244 lies\n"}, // the high land's edge, with the land
    {0xAEC9BCB9, // 163 Whale
     "0 240 112 160 lies\n"}, // the shore below: only its top shows
    {0x13DCA064, // 164 Island
     "0 240 112 160 lies\n"}, // the shore below: only its top shows
    {0xA4A67130, // 189 Medabot Island - Port with the submarine
     "edge\n"
     "0 240 176 240 lies\n"}, // the water and the submarine
    {0xDABF1EFE, // 102 Medaropolis school, first floor
     "48 112 56 216 216 on=24 sides=0 floor\n" // the ceilings, as high as the walls
     "272 336 56 216 216 on=24 sides=0 floor\n"
     "112 272 56 128 104 sides=0 floor\n"
     "48 336 216 288 264 sides=0 floor\n"
     "112 176 128 216 lies\n" // the courtyard's flower beds
     "176 224 128 144 lies\n"
     "208 272 128 216 lies\n"
     "169 232 192 216 lies\n"
     "212 232 216 220 lies\n"},
    {0x099A1B1D, // 112 Medaropolis school, second floor
     "48 112 56 216 216 on=24 sides=0 floor\n" // the ceilings, as high as the walls
     "272 336 56 216 216 on=24 sides=0 floor\n"
     "16 160 216 312 312 on=24 sides=0 floor\n"
     "112 272 56 128 104 sides=0 floor\n"
     "160 336 216 288 264 sides=0 floor\n"
     "112 272 128 216 lies\n"}, // the courtyard, a floor below
    {0x27AEE280, // 36 cave, first level
     "cave\n"},
    {0xF07875BE, // 37 cave, second level
     "cave\n"},
    {0xED84936E, // 38 cave, third level
     "rock whole\n"},
    {0xCAB5AB1B, // 39 cave, the scrap room
     "rock whole\n"},
    {0x44B7E1F9, // 146 underground hall
     "rock whole\n"
     "80 160 96 112 100\n" // the ring: its rim, back, sides and front, the posts by the steps
     "64 80 96 195 183 wall=70 floor\n"
     "160 176 96 195 183 wall=166 floor\n"
     "80 104 175 195 183 floor\n"
     "136 160 175 195 183 floor\n"
     "104 112 172 199 184 floor\n"
     "128 136 172 199 184 floor\n"},
    {0x7C2EE003, // 147 underground quarters
     "rock whole\n"},
    {0x08A9D3F6, // 148 underground vault
     "rock whole\n"},
    {0xF852F5F6, // 149 underground maze
     "rock whole\n"},
    {0x0DFECA1B, // 80 Castle - Downstairs
     "rock\n"},
    {0x5DE95846, // 81 Castle - Even more downstairs
     "rock\n"},
    {0xFE8D4676, // 83 Castle - Downstairs even further
     "rock\n"},
    {0x75904BD3, // 167 Fort Fiyun - Farm
     "rock\n"},
    {0xBF01DFCE, // 168 Fort Fiyun - Flowerbeds
     "rock\n"},
    {0x64C2DFFA, // 169 Fort Fiyun - Dorm room
     "rock\n"
     "49 63 208 248 242\n"
     "49 63 256 296 290\n"
     "81 95 208 248 242\n"
     "81 95 256 296 290\n"
     "113 127 208 248 242\n"
     "113 127 256 296 290\n"},
    {0xC8379659, // 184 Fort Fiyun - Pipe Maze
     "rock\n"},
    {0x23D2C3B9, // 185 Fort Fiyun - Tank Room
     "rock\n"},
    {0x7E435ED4, // 9 Riverview Public School - Second Floor
     "rock\n"
     "walls=24\n"},
    {0x06C20846, // 24 Medabots Research Center - Backroom
     "rock\n"
     "134 298 32 55 36\n"}, // the pit's back glass
    {0xD73DD387, // 59 Medabot Island - Diner
     "rock\n"},
    {0x3AB393A8, // 70 Castle - Entrance
     "rock\n"},
    {0x7B904875, // 73 Castle - After Elevator
     "rock\n"},
    {0x92AC2442, // 96 Medaropolis Area 2 - Medamall
     "rock\n"},
    {0xC38F57AF, // 97 Medaropolis Area 2 - Medamall floor 2
     "rock\n"},
    {0x7C486C1F, // 113 Rosewood Private School - Second Floor - 7 - Teachers Lounge
     "rock\n"},
    {0x46B84FAC, // 122 Medaropolis Area 3 - Awano
     "rock\n"},
    {0x6FBEA322, // 142 Rubberobo Secret Base - Entrance
     "rock\n"},
    {0x0481C31A, // 143 Rubberobo Secret Base - Dorm
     "rock\n"
     "0 13 216 264 lies\n"}, // the big pipe
    {0xE5E60C4A, // 2 Riverview Public School - Ground Floor
     "rock\n"
     "walls=24\n"},
    {0x58C5912F, // 153 Kodine Kingdom - Ball Room
     "rock\n"},
    {0x2CBAA4B1, // 154 Kodine Kingdom - Sleeping Quarters
     "rock\n"},
    {0x5021B8CC, // 157 Kodine Kingdom - Shop
     "rock\n"},
    {0x0780F969, // 23 Medabots Research Center - Entrance
     "rock\n"
     "21 123 64 87 68\n"}, // the pit's back glass
    {0x9DCEE00A, // 44 Medabot Island - Port
     "edge\n"},
    {0xC0565C0A, // 152 Kodine Kingdom - Entrance
     "walls=24 face=20\n"
     "48 96 110 128 122\n" // the laid tables, one before the other
     "48 96 142 160 154\n"
     "48 96 174 192 186\n"
     "240 288 110 128 122\n"
     "240 288 142 160 154\n"
     "240 288 174 192 186\n"},
    {0x187A682A, // 137 Medabots Corporation, the big glass
     "40 72 66 110 90\n"
     "32 40 73 114 103\n"
     "72 80 73 114 103\n"
     "49 63 100 119 101 on=0 sides=0\n"
     "232 264 66 110 90\n"
     "224 232 73 114 103\n"
     "264 272 73 114 103\n"
     "241 255 100 119 101 on=0 sides=0\n"
     "88 120 130 174 154\n"
     "80 88 137 178 167\n"
     "120 128 137 178 167\n"
     "97 111 164 183 165 on=0 sides=0\n"
     "184 216 130 174 154\n"
     "176 184 137 178 167\n"
     "216 224 137 178 167\n"
     "193 207 164 183 165 on=0 sides=0\n"},
    {0xD7CB65AA, // 136 Medabots Corporation, the desks
     "56 88 114 158 138\n"
     "48 56 121 162 151\n"
     "88 96 121 162 151\n"
     "65 79 148 167 149 on=0 sides=0\n"
     "168 200 114 158 138\n"
     "160 168 121 162 151\n"
     "200 208 121 162 151\n"
     "177 191 148 167 149 on=0 sides=0\n"},
    {0x00E4EEF7, // 88 Medaropolis Area 1 - Medashop - Floor 2
     "walls=0\n"
     "64 208 57 118 77\n" // the machines
     "64 208 137 198 157\n"},
    {0xFED532D9, // 172 Underground Colony - Hexagon Room
     "95 146 110 142 137 sides=0\n"
     "112 129 142 174 lies\n"}, // the steps
    {0x2412110F, // 111 Rosewood Private School - the courtyard
     "41 56 59 132 127\n" // the flower bed on the left
     "56 72 61 116 111\n"},
    {0x5F969AEE, // 26 Medabots Research Center - Nae's room
     "29 131 64 87 68\n"}, // the pit's back glass
    {0xB2A331F2, // 129 the flats, a landing
     "walls=24\n"},
    {0xCE25E4FF, // 130 the flats, a landing
     "walls=24\n"},
    {0x494CC3D4, // 45 Medabot Island - the ship's bow
     "walls=0\n"},
    {0x17491BD8, // 150 the ice hall
     "walls=0\n"},
    {0xBD73A1CE, // 33 Mt. Odoro - Right side
     "walls=0\n"},
    {0x4BE9769D, // 87 Medaropolis Area 1 - Medashop - Floor 1
     "walls=0\n"},
    {0x6E408473, // 89 Medaropolis Area 1 - Medashop - Floor 3
     "walls=0\n"},
    {0xD2382567, // 170 Underground Colony - Garden
     "walls=0\n"},
    {0x04BF16F8, // 171 Underground Colony - Control room
     "walls=0\n"},
    {0xE998F334, // 156 Kodine Kingdom - Dungeon
     "walls=0\n"},
};
