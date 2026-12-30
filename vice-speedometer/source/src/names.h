// The names of the vehicles, by model. Made by tools/make_names.py: change nothing here.
#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>

namespace sp {

struct VehicleName {
    uint64_t model;
    const char* name;
};
inline constexpr VehicleName kVehicleNames[] = {  // by model, from low to high
    {0x00408EADCA42BEF4ull, "Seacab"},  // seacab
    {0x006FB8715D528CAEull, "'19 Buffalo"},  // buffalo6
    {0x01707A893E970344ull, "300-H"},  // duster2
    {0x01A1AE9AB2380F78ull, "Dominator"},  // dominator
    {0x036FE6FD0A3959A0ull, "Pulsebike"},  // pulsebike
    {0x04183F18C5BB63B7ull, "Bus (Damaged)"},  // bus2_dmg
    {0x047F7E807B407545ull, "Outlaw"},  // outlaw
    {0x0664E3ECEF2012C2ull, "'72 Cliffhanger"},  // cliffhanger
    {0x071F190F26C024CCull, "'83 Moocher"},  // moocher
    {0x074C429DDE950BC5ull, "SFB 1000"},  // sfb1000
    {0x08B52B6B0C6D8F2Cull, "Chavos XS"},  // chavosxs
    {0x090032E09079F6FEull, "Bison 1800"},  // bison1800
    {0x096412BE222F408Bull, "'98 Feroci"},  // feroci
    {0x0969E976D376E60Bull, "Landstalker XL"},  // landstalker2
    {0x0AF5430C4343839Eull, "500"},  // blade500
    {0x0BB9FDEFC4BDE3DBull, "Police Riot"},  // riot
    {0x0BC314DB3E5FF14Full, "Sandking XT"},  // sandkingxt
    {0x0BF60E4074345147ull, "'72 Picador"},  // picador
    {0x0D9CA116D9C1B64Aull, "Metrotrain"},  // metrotrain2
    {0x1064EA864C37F874ull, "Swamp Blaster"},  // swamp
    {0x10880FEC5B245C35ull, "Airgator"},  // airgator
    {0x109C27150483CB0Full, "Dorado"},  // dorado
    {0x10B562DEC1E138AAull, "'67 Dominator Buggy"},  // dominatorbuggy
    {0x10D323D555AC74DBull, "Sanchez"},  // sanchez
    {0x1226EFAFEE3CCE80ull, "Granger"},  // granger
    {0x12AD0BECCB5DE87Cull, "Garda"},  // coastguard
    {0x132AA45AE110FEDBull, "Torlan"},  // torlan
    {0x13BE53D008CE965Full, "Yakuruna"},  // yakuruna
    {0x14A504B2366C4081ull, "Dump"},  // dump
    {0x14B868D41CBF2B96ull, "Fortune"},  // fortune
    {0x15A062E3FD993486ull, "Trailer"},  // traileruld2
    {0x1798B68C10F9C5D6ull, "Riata"},  // riata
    {0x17CBD2686317A450ull, "Taco Van"},  // taco
    {0x17E47FD641C94862ull, "Sultan"},  // sultan
    {0x1894B0C683E7E218ull, "Squalo"},  // squalo
    {0x1A57DBC37E9F7092ull, "Greta"},  // greta
    {0x1AE7FB9402B19C09ull, "Trailer"},  // trailercar
    {0x1B71D2901009EB57ull, "SuperVolito"},  // supervolito
    {0x1D607A69053F1E1Dull, "Sea Enchantress"},  // seaenchantress
    {0x1D8B67FC5923E749ull, "Freight Trailer"},  // freighttrailer
    {0x1E24E10BAA8F013Aull, "Lifta"},  // forklift
    {0x1E4C5B339626C217ull, "Gauntlet Hellfire"},  // gauntlet4
    {0x218ED6596DF2B209ull, "Marshall"},  // marshall
    {0x21D5061307A28EDCull, "'78 Journey"},  // journey
    {0x22E9AE3CD4DC5EFFull, "Seashark"},  // seashark
    {0x233129AD7F008CCFull, "Astron"},  // astron
    {0x2334AD44ED971FF4ull, "Schutzen"},  // schutzen
    {0x23C17EE8ED35894Aull, "8F Drafter"},  // drafter
    {0x253F459366E7DC59ull, "Dibnah"},  // dibnah
    {0x2559BA9E0E35B891ull, "'95 Trotter"},  // trotter
    {0x263BED25BE0A4AFAull, "'80 Impaler"},  // impaler6
    {0x27169B29EB40B641ull, "Cargobob"},  // cargobob
    {0x272CFEA2B47C0A26ull, "'70 Reclaimer"},  // reclaimerclassic
    {0x2B33B0680B745963ull, "AML C2"},  // traincar2
    {0x2C2AED8CDC208C27ull, "'85 Blista"},  // blista2
    {0x2C53994D504CB073ull, "Reclaimer"},  // reclaimer
    {0x2D3AD15FD56BCBC0ull, "Voyager"},  // voyager
    {0x2E0B7176D1978A5Cull, "Dubsta"},  // dubsta
    {0x2E5F37F8732E594Full, "Mule"},  // mule
    {0x2E6077A8514A5F6Cull, "Quad Trailer"},  // quadtrailer
    {0x2F81C06CC0A606B0ull, "'32 Hustler"},  // hustler
    {0x30034415462A23E1ull, "Vigero ZX Convertible"},  // vigero3
    {0x303FCE14BF767611ull, "Alvino V1"},  // alvinov1
    {0x321B763D05866BADull, "Cypher"},  // cypher
    {0x32C29D59D28ACF7Aull, "Nepa"},  // nepa
    {0x334A71C4C0F2E29Eull, "Primo"},  // primo
    {0x36A5593334CF0B3Aull, "Bale Trailer"},  // baletrailer
    {0x36D5B35F2DB4DECFull, "Airmule"},  // airmule
    {0x370BE17E0B6B7ED5ull, "Sugoi"},  // sugoi
    {0x37BBC46694970469ull, "Wastelander"},  // wastelander
    {0x384976E3228FB145ull, "'99 Fieldmaster"},  // tractor2
    {0x3907B800D6180FB1ull, "PMP 700"},  // pmp700
    {0x3A3B70BC9FAEDEE9ull, "'67 Yosemite"},  // yosemite
    {0x3B0670BEA7102573ull, "Ambulance"},  // ambulance
    {0x3B2B126772B99471ull, "Inflatable Flamingo"},  // inflatableflamingo
    {0x3CBD42C50F146E14ull, "Boomazoom"},  // mobilityscooter
    {0x3D45E1E69EC09232ull, "'72 Tulip"},  // tulip
    {0x3D4C96A3B2BD14FEull, "Trailer"},  // trailerboats3
    {0x3E06C57806FDECD2ull, "Asterope GZ"},  // asterope2
    {0x3E44C05A19E2EBBDull, "APC"},  // apc
    {0x3E6C5CF47EB6609Dull, "Lectro"},  // lectro
    {0x3F0D910B190DB6FCull, "'80 Yankee"},  // towtruck
    {0x3FF96578A9E94CCEull, "'77 Manana"},  // manana
    {0x40992EE4E6B8203Dull, "Baller ST-D"},  // baller8
    {0x42DC813EB4C33611ull, "Kamacho"},  // kamacho
    {0x4491DD0C59FF2889ull, "'61 Sungrazer"},  // sungrazer
    {0x449A8943A9DA8B26ull, "MB2-10"},  // mb210
    {0x45F41128D3E3CCE2ull, "Growler"},  // growler
    {0x460AE9E4BC7992D1ull, "APOC"},  // zion2
    {0x475005FA83394E3Eull, "Crusher"},  // crusher
    {0x4788466D317AC90Cull, "L35P"},  // lurepredator
    {0x482842F930E9CB85ull, "Trailer"},  // trailergenerator
    {0x4892BE1F9E76DE37ull, "Banshee"},  // banshee
    {0x48AE8B3AD2BCF538ull, "'68 Stallion"},  // stallion
    {0x4956E53AFB9AE09Aull, "'85 Sentinel"},  // sentinelclassic2
    {0x4987C27AFC041E6Dull, "Ambulance"},  // ambulance2
    {0x49BCB0CD2D5CEE43ull, "Dashound"},  // coach
    {0x4A107770FE63D53Aull, "'07 Buffalo"},  // buffalo
    {0x4B07DB8965F39AB4ull, "Trailer"},  // trailerfuel
    {0x4B82320CC5293143ull, "Verus"},  // verus
    {0x4BAA0F622BBAB2ADull, "XLS"},  // xls
    {0x4C4015FEB328AF2Cull, "'85 Futo"},  // futo
    {0x4D2A4F546914F0A4ull, "'74 Vamos"},  // vamos
    {0x4D7D198C1208432Dull, "Kit Car"},  // wymankitcar
    {0x4F0A932DE35A0E73ull, "Ridgway"},  // ridgway
    {0x4F973E5E23201EB3ull, "'92 Patriot"},  // patriot3
    {0x5003005B5D442414ull, "'84 Bobcat XL"},  // bobcatxl
    {0x502184DCCEADEC47ull, "Manchez"},  // manchez
    {0x503D4B6178ED53FFull, "Schafter V12"},  // schafter3
    {0x51FE21298AB08763ull, "LomBike"},  // lombike
    {0x5206C866C9A12887ull, "Baggage Trailer"},  // trailerbaggage2
    {0x524EE43F28963650ull, "Gooseneck Trailer"},  // trailergooseneck
    {0x53A3F4AE497E0C3Bull, "Furia"},  // furia
    {0x5414B212485DF7C9ull, "Sandking XL"},  // sandking_4dr
    {0x541613F9417C82BAull, "'96 Infernus"},  // infernus2
    {0x56A1339AB42CC155ull, "Azure"},  // azure
    {0x585D8E38D55ED8B4ull, "Iota"},  // iota
    {0x58FC7079F9A30ABAull, "Police Maverick"},  // polmav
    {0x590417B30B283C70ull, "Kayak"},  // kayak
    {0x590D9A862B150F3Bull, "Trailer"},  // trailerlivestock
    {0x59428F74A4FF74E6ull, "Shasa"},  // shasa
    {0x5C11A6E01395A464ull, "Sedna"},  // sedna
    {0x5C47104599AA0B25ull, "'65 Dominator"},  // dominatorclassic
    {0x5CC62112F58B4E42ull, "Ragno"},  // ragno
    {0x5E5E5958D4AD69D2ull, "Boat Trailer"},  // trailerboats4
    {0x5E9E7A5F19DC7A1Aull, "'65 Buccaneer"},  // buccaneer
    {0x6034E585C058FD02ull, "'95 Bison"},  // bison4
    {0x606B327520962239ull, "'78 Tulip M-100"},  // tulip2
    {0x61E7A0A5901B7F5Cull, "Ripley"},  // ripley
    {0x64784D26585B4C19ull, "Freight Container"},  // freightgrain
    {0x64C00B97DCD65192ull, "Aphid"},  // aphid
    {0x65A46D35B8A9CFADull, "'70 Ganado"},  // ganado
    {0x67A1CBFE0ADDFD54ull, "Mammatus"},  // mammatus
    {0x684A6B97B6B0AC27ull, "Bus"},  // bus2
    {0x6B51DDE796318472ull, "'65 Chino"},  // chino
    {0x6C0088BE0B1440A1ull, "P-996 LAZER"},  // lazer
    {0x6CA96923A869BA29ull, "'93 Arcturus"},  // arcturus
    {0x6D2E53BDC0867BE1ull, "'98 Burrito"},  // burrito
    {0x70D54E4D43616BCBull, "BMX"},  // bmx
    {0x719E595BD68E4625ull, "020"},  // jet
    {0x72373068D9E0599Eull, "'98 Stanier"},  // stanier
    {0x72439F02BA1A9AC3ull, "'67 Transgressor"},  // transgressor
    {0x7261F9EAA39B720Eull, "Maverick"},  // maverick
    {0x72B512241F9BB986ull, "Shifter"},  // shifter
    {0x72D7BF7ED381CA0Cull, "Dominator GT"},  // dominator9
    {0x72FF33CB56CBAFCBull, "Caracara 4x4"},  // caracara4x4
    {0x736D06980A834213ull, "Carbon RS"},  // carbonrs
    {0x743D62FABE07D567ull, "'85 Hemming"},  // hemming
    {0x7859CDC26928CE2Dull, "Caddy"},  // caddy
    {0x785D0AEFE4DFABBBull, "Crake"},  // crake
    {0x786497C08FD081F8ull, "Pontoon"},  // pontoon
    {0x78BDE0055076A5DEull, "'85 Woodland"},  // woodland
    {0x7929BE798B1D0469ull, "Calder"},  // calder
    {0x7B4E1D9F1CB85552ull, "Wyman Trailer"},  // trailerwyman
    {0x7BC49229355A3150ull, "'64 Mamba GT"},  // mambagt
    {0x7D26ACDBD3BCB481ull, "Trailer"},  // trailersmall
    {0x7D409A35DAD5745Bull, "'77 Phoenix"},  // phoenix
    {0x7F6580222551992Eull, "Wheelchair"},  // wheelchair
    {0x80E3E11FE143AFD4ull, "Erode"},  // erode
    {0x812159B63354BDF5ull, "Advert Trailer"},  // traileradvert
    {0x813B4B530E463889ull, "Brigade"},  // brigade
    {0x81641535832FBD74ull, "D7700"},  // tiptruck
    {0x81BDC927EE9C8D03ull, "Bison"},  // bison
    {0x81C17FD1616D25F4ull, "Akane"},  // akane
    {0x82626DC593D0A997ull, "DZY 80"},  // dzy80
    {0x82DB2B6C2C21A79Aull, "Swift"},  // swift
    {0x833F7939ECB6A4E3ull, "Rhino Tank"},  // rhino
    {0x879E06ECBD2569E2ull, "Gresley XT"},  // gresleyxt
    {0x87B4C6DC5B0F23AEull, "Sprayer"},  // sprayer
    {0x87B6C9B709DD0B2Full, "Esskey"},  // esskey
    {0x896C98E9E590C2EBull, "Yosemite 1500"},  // yosemite1500
    {0x8970C692A0DAE75Cull, "Trailer"},  // traileruld1
    {0x89A0FB6C8537830Eull, "'69 Gauntlet Custom"},  // gauntlet5
    {0x8AB3B730A31FA764ull, "Trailer"},  // trailerbox
    {0x8B94586263CA99C1ull, "Bus (Wrecked)"},  // bus2_frag
    {0x8BE72B3190F3264Eull, "Valkyrie"},  // valkyrie
    {0x8DB3B5E206EACA67ull, "'85 Emperor"},  // emperor
    {0x8EA8FC103C513F9Aull, "Fan-E"},  // eboost
    {0x8F3AF4A6D6096AE5ull, "Bison 3800"},  // bison3800
    {0x8FDCF2BD589C7CA0ull, "Rental Bus"},  // rentalbus
    {0x8FFF5E427EB5B1CEull, "Trailer"},  // trailertip
    {0x910B1F8191B0BE04ull, "Jugular"},  // jugular
    {0x9132B1FA6B156C7Cull, "Emerus"},  // emerus
    {0x93081C85322F5E40ull, "Spreader"},  // spreader
    {0x94A0AD092C470C9Dull, "Avarus"},  // avarus
    {0x95419D130DB9CFC8ull, "Baggage Trailer"},  // trailerbaggage1
    {0x964E35F77D2E6F77ull, "Buzzard"},  // buzzard
    {0x9694FFEC76339500ull, "'74 Youga"},  // youga2
    {0x96CED66C211414EDull, "Aleutian"},  // aleutian
    {0x96E180FBD7265F71ull, "'79 Youga XL"},  // yougaxl
    {0x96F79E5E3405B7E9ull, "Coquette"},  // coquette4
    {0x973E6181F0D879DDull, "Tailgater S"},  // tailgater2
    {0x98616824B640027Aull, "Thrax"},  // thrax
    {0x98DF87F7F6F8963Dull, "Rebla GTS"},  // reblagts
    {0x9B5FFA9D722EF2D7ull, "Rhode"},  // rhode
    {0x9C1EF98E53D915CFull, "Freight Train"},  // freight
    {0x9D6CE81487AAFE39ull, "Freight Car"},  // freightcar
    {0x9E726DFFC8D22DECull, "Sovereign 107"},  // sovereign107
    {0x9F174535F0776A5Bull, "Pumper"},  // firetruk2
    {0x9F29DF31FB88898Full, "'95 Bison 900"},  // bison900
    {0xA01897A6CC17886Aull, "Toros"},  // toros
    {0xA10BB1F7EDA7D841ull, "Streamer 216-C"},  // 216cstreamer
    {0xA12D0ADFB58E0BC1ull, "Shamal"},  // shamal
    {0xA2D98D0BFF75BABBull, "Hauler"},  // hauler
    {0xA31EFFE428B7274Cull, "Nightblade"},  // nightblade2
    {0xA3BA78A119B73731ull, "Guardian TX2"},  // guardiantx2
    {0xA44599A225B944EEull, "Duster"},  // duster
    {0xA4E829B7E368EF47ull, "Nimbe"},  // nimbe
    {0xA50F1E0137DD851Full, "Montagne XL"},  // montagnexl
    {0xA63BAA8E11CBBCFFull, "DZY 200"},  // dzy200
    {0xA6476A758597B199ull, "'72 Deviant"},  // deviant
    {0xA71A14DE62ABC578ull, "Sea Sparrow"},  // seasparrow
    {0xA7F6AF9F0637077Cull, "'95 Cheetah"},  // cheetah2
    {0xA8E5B3B75595F855ull, "Rubble"},  // rubble
    {0xA8F68CE7E46E0D83ull, "'95 Impaler SZ"},  // impaler5
    {0xAB50F48174204E80ull, "Carbonizzare"},  // carbonizzare
    {0xAB82B7E169E2278Eull, "'97 Penumbra FF"},  // penumbraff
    {0xAB8A9425D879B1C4ull, "Montagne"},  // montagne
    {0xABC6A0AF403D7B74ull, "Zombie Bobber"},  // zombieb
    {0xAC66DA55BED1EB5Full, "Baller"},  // baller2
    {0xAE4C6DB4025AB2FEull, "'77 Bandito"},  // bandito
    {0xAEBBE86DFF3FAC68ull, "'82 Crawler"},  // crawler
    {0xAF87F68524660D3Cull, "L20S"},  // skivvy
    {0xAFB9906D03F76A66ull, "Sojourn"},  // minivan
    {0xAFBE251620DAF34Dull, "Dodo"},  // dodo
    {0xB0BE6E84D970FC62ull, "'71 Parkland"},  // parkland
    {0xB1AABBE379E6C06Bull, "'97 Benson"},  // benson
    {0xB237161F01B3A9ADull, "Boat Trailer"},  // trailerboats2
    {0xB30F87FE30CA5AC0ull, "Willard"},  // willard
    {0xB59FFDA014CF5C1Aull, "'32 Golfer"},  // golfcarthotrod
    {0xB65A13C589DAA389ull, "Inflatable Towring"},  // inflatabletowring
    {0xB6D4DCD1E5ACCBE0ull, "Vitello"},  // vitello
    {0xB74B3DC9EF39491Eull, "'81 Walton"},  // walton
    {0xB8A9409BD69C586Cull, "Scorcher"},  // scorcher
    {0xB93E52D4DD9036FFull, "AML 205"},  // train
    {0xB961DE72C18EDF77ull, "'82 Caddy"},  // caddy2
    {0xB9B9435DF4F32CE5ull, "'55 Bobcat 500"},  // declasse500
    {0xBACEFD457E065833ull, "Marquis"},  // marquis
    {0xBBE573F0B7DA49A8ull, "Double-T"},  // double
    {0xBCAF15C845737BDDull, "Vivanite"},  // vivanite
    {0xBD6121AD56729DC4ull, "'99 Stockade"},  // stockade
    {0xBF0A70C52349C98Full, "Stanier G2"},  // stanierg2
    {0xBFB1B6CF400D352Aull, "Mesa"},  // mesa
    {0xC38702A78B32861Bull, "Shuttle"},  // shuttle
    {0xC4B9356855245200ull, "015A"},  // jet2
    {0xC5101D817A676095ull, "'56 Slamvan"},  // slamvan
    {0xC5BD523449A93C6Full, "Flatdeck"},  // flatdeck
    {0xC5D7B9CD1CA9D5DEull, "B3000 Excavator"},  // digger
    {0xC5DFEB180225A12Aull, "Tempesta"},  // tempesta
    {0xC6046E50D9AAB079ull, "Boat Trailer"},  // trailerboats1
    {0xC63881012176A9D4ull, "'72 Enduro"},  // enduro
    {0xC6886898E7AAE4AFull, "Aerobike"},  // tribike
    {0xC7D11853C8F8DDBDull, "Trailer"},  // trailerfood
    {0xC7F646CD87F9A2F4ull, "FCR 1000"},  // fcr
    {0xC82C4ABAAC7897A2ull, "Bombora"},  // bombora
    {0xC90B5928E300DA7Full, "Cruiser"},  // cruiser
    {0xC9B18CF6B7CCF553ull, "Dominator ASP"},  // dominator7
    {0xCA0D7CD291657C2Aull, "Como"},  // dinghy
    {0xCAD62DB35E82D608ull, "Vectre"},  // vectre
    {0xCECE28CC3ED61D3Eull, "Spritz"},  // spritz
    {0xD13C87879EDBAE35ull, "'88 Comet"},  // cometretro
    {0xD15B07BA93B816BDull, "'50 Hermes"},  // hermes
    {0xD1AC77F0E14DBC67ull, "Volatus"},  // volatus
    {0xD3A19CECE719C563ull, "'90 Elegy"},  // elegy
    {0xD71B36A1BD18A62Cull, "'64 Coquette"},  // coquette2
    {0xD8AD81C94214C243ull, "FR36"},  // fr36
    {0xD955DFF62D34D472ull, "'20 Impaler"},  // meritlx
    {0xD97CB42A0C5CC67Dull, "Paragon"},  // paragon
    {0xD9B8ECE077B55D68ull, "'92 Grouse"},  // grouse
    {0xD9DFB2A33DCC6CD0ull, "Packer"},  // packer
    {0xDA58F0E6EFC40711ull, "Animus"},  // animus
    {0xDB4399E43A1C19DEull, "Bulldozer"},  // bulldozer
    {0xDB8CB92A4CBA3353ull, "Trailer"},  // trailerjetfuel
    {0xDDAEB6DEB3F0CBDAull, "Trailer"},  // trailermotorbike
    {0xDDED95FD84DEC483ull, "TR5000"},  // tankercar
    {0xDDEF8843112B2F92ull, "Biff"},  // biff
    {0xDEAC79748CD8CB2Cull, "Contender"},  // contender
    {0xDFEDAFE6AF0544CAull, "Jubilee"},  // jubilee
    {0xE083106878133705ull, "Nimbus"},  // nimbus
    {0xE0E74980BEB45423ull, "'59 Devanity"},  // devanity
    {0xE10EC77986103679ull, "Cavalcade XL"},  // cavalcade3
    {0xE1548070616D0EAAull, "'73 Injection"},  // bfinjection4
    {0xE2DB600C92AC9F01ull, "Zorrusso"},  // zorrusso
    {0xE335F1738A073FEBull, "TH42 Telehandler"},  // telehandler
    {0xE35F4C932B2E9C3Full, "Windsor Drop"},  // windsor2
    {0xE37CF089BDAFE9F0ull, "Neon"},  // neon
    {0xE5735C4129014981ull, "'55 Stanier"},  // stanier55
    {0xE629C6719A92536Full, "Grain Trailer"},  // graintrailer
    {0xE6D023B848F1A02Cull, "'84 Rebel"},  // rebel
    {0xE72C86983FEF4C16ull, "Lowline"},  // lowline
    {0xE8C66FF6F335D9C2ull, "Clarion"},  // clarion
    {0xE9C20F736C4ECA84ull, "Boat Trailer"},  // trailerboats5
    {0xEAA63C6E490A96D5ull, "Granger 3600LX"},  // granger3600lx
    {0xEAAF21F38026627Dull, "Coquette"},  // coquette
    {0xEB823EA1DAEE0460ull, "Cretacean"},  // cretacean
    {0xEBFC100021CE01E2ull, "'90 Lasso"},  // lasso
    {0xEEBAE6AD3830E800ull, "Airport Bus"},  // airbus
    {0xEED924E131E0F119ull, "700 GT"},  // speeder700gt
    {0xEF09B242B682B9A9ull, "Furrow TC 2350"},  // furrowtc2350
    {0xEFA16C1FC306C197ull, "'81 Phantom Custom"},  // phantom3
    {0xEFBDE46D13A6E565ull, "Boxville"},  // boxville
    {0xF061C09618DF81F2ull, "Comet S2"},  // comet7
    {0xF1F7FF01F23FE089ull, "Rumpo"},  // rumpo
    {0xF2126B1FE8E6E83Cull, "Raiden"},  // raiden
    {0xF213540D1A44A7F7ull, "Penumbra"},  // penumbra
    {0xF2AE22B4FF884488ull, "Bogan"},  // bogan
    {0xF3482F1C2BBA4F6Full, "Mucker"},  // muckspreader
    {0xF5CCDB992CA0BFD0ull, "Airtug"},  // airtug
    {0xF6A2671DB763F034ull, "Allander"},  // allander
    {0xF72D33977C9E3BBBull, "Street Blazer"},  // blazer4
    {0xF859BABFBA9680C7ull, "Intruder"},  // intruder
    {0xF8725D4D916C3935ull, "Montagne Pickup"},  // montagnepu
    {0xF93024C990FA5BEEull, "CR5013"},  // crane
    {0xF9C61F0E90752BEDull, "Mallard"},  // mallard
    {0xFA7E8F53297907DCull, "Tao"},  // tao
    {0xFBE64412FD712CE6ull, "Speedo"},  // speedo
    {0xFC18BB001EEEAB2Full, "Schafter S"},  // schafters
    {0xFC18EF4CCE88602Dull, "Itali RSX"},  // italirsx
    {0xFC6D3606FCE5C4B4ull, "Metromule"},  // metromule
    {0xFD47A5EC186F2E11ull, "V-STR"},  // vstr
    {0xFD51227D82ADB62Full, "Trailer"},  // trailersmoker
    {0xFD7543F31248CA3Aull, "'82 Ruiner"},  // ruiner
    {0xFD9FB6022CD2E727ull, "'70 Riata"},  // riataclassic
    {0xFDA9BEA1D416F987ull, "Blast"},  // blast
    {0xFDC2384703533C75ull, "'86 Rancher"},  // rancher
    {0xFDF0D712CD97F52Cull, "'95 Hellion"},  // hellion
    {0xFE29572E616C25ADull, "Trailers"},  // trailers
};
// nullptr: not one of the game's own
inline const char* vehicleName(uint64_t model) {
    const auto at = std::lower_bound(std::begin(kVehicleNames), std::end(kVehicleNames), model, [](const VehicleName& v, uint64_t m) { return v.model < m; });
    return at != std::end(kVehicleNames) && at->model == model ? at->name : nullptr;
}

}  // namespace sp
