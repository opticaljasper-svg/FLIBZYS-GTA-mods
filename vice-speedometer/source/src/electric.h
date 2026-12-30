// Which vehicles run on a battery. The game has no function that says so. Models: the low 64 bits of MurmurHash3 x64_128 of the name.
#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>

namespace sp {

// Electric whatever the tank says.
constexpr uint64_t kElectric[] = {
    0xE37CF089BDAFE9F0ull,  // neon
    0xF2126B1FE8E6E83Cull,  // raiden
    0x8EA8FC103C513F9Aull,  // eboost
    0x3CBD42C50F146E14ull,  // mobilityscooter
};
// Without a petrol tank for another reason: no engine, or not a car. Any other vehicle without one is taken for electric.
constexpr uint64_t kNoTank[] = {
    0xA10BB1F7EDA7D841ull,  // 216cstreamer
    0x10880FEC5B245C35ull,  // airgator
    0x36D5B35F2DB4DECFull,  // airmule
    0x56A1339AB42CC155ull,  // azure
    0x36A5593334CF0B3Aull,  // baletrailer
    0x0AF5430C4343839Eull,  // blade500
    0x70D54E4D43616BCBull,  // bmx
    0xC82C4ABAAC7897A2ull,  // bombora
    0x04183F18C5BB63B7ull,  // bus2_dmg
    0x8B94586263CA99C1ull,  // bus2_frag
    0x7929BE798B1D0469ull,  // calder
    0x27169B29EB40B641ull,  // cargobob
    0xE8C66FF6F335D9C2ull,  // clarion
    0x12AD0BECCB5DE87Cull,  // coastguard
    0x785D0AEFE4DFABBBull,  // crake
    0xEB823EA1DAEE0460ull,  // cretacean
    0xC90B5928E300DA7Full,  // cruiser
    0x253F459366E7DC59ull,  // dibnah
    0xAFBE251620DAF34Dull,  // dodo
    0xA44599A225B944EEull,  // duster
    0x01707A893E970344ull,  // duster2
    0xA63BAA8E11CBBCFFull,  // dzy200
    0x82626DC593D0A997ull,  // dzy80
    0xC5BD523449A93C6Full,  // flatdeck
    0x14B868D41CBF2B96ull,  // fortune
    0x9C1EF98E53D915CFull,  // freight
    0x9D6CE81487AAFE39ull,  // freightcar
    0x64784D26585B4C19ull,  // freightgrain
    0x1D8B67FC5923E749ull,  // freighttrailer
    0xE629C6719A92536Full,  // graintrailer
    0x743D62FABE07D567ull,  // hemming
    0x3B2B126772B99471ull,  // inflatableflamingo
    0xB65A13C589DAA389ull,  // inflatabletowring
    0x719E595BD68E4625ull,  // jet
    0xC4B9356855245200ull,  // jet2
    0x590417B30B283C70ull,  // kayak
    0x6C0088BE0B1440A1ull,  // lazer
    0x51FE21298AB08763ull,  // lombike
    0xF9C61F0E90752BEDull,  // mallard
    0x67A1CBFE0ADDFD54ull,  // mammatus
    0xBACEFD457E065833ull,  // marquis
    0x7261F9EAA39B720Eull,  // maverick
    0xFC6D3606FCE5C4B4ull,  // metromule
    0x0D9CA116D9C1B64Aull,  // metrotrain2
    0x32C29D59D28ACF7Aull,  // nepa
    0xE083106878133705ull,  // nimbus
    0x58FC7079F9A30ABAull,  // polmav
    0x786497C08FD081F8ull,  // pontoon
    0x036FE6FD0A3959A0ull,  // pulsebike
    0x2E6077A8514A5F6Cull,  // quadtrailer
    0xB8A9409BD69C586Cull,  // scorcher
    0x00408EADCA42BEF4ull,  // seacab
    0x1D607A69053F1E1Dull,  // seaenchantress
    0x22E9AE3CD4DC5EFFull,  // seashark
    0xA71A14DE62ABC578ull,  // seasparrow
    0x5C11A6E01395A464ull,  // sedna
    0xA12D0ADFB58E0BC1ull,  // shamal
    0x59428F74A4FF74E6ull,  // shasa
    0xAF87F68524660D3Cull,  // skivvy
    0xEED924E131E0F119ull,  // speeder700gt
    0x1894B0C683E7E218ull,  // squalo
    0x1B71D2901009EB57ull,  // supervolito
    0x82DB2B6C2C21A79Aull,  // swift
    0xDDED95FD84DEC483ull,  // tankercar
    0xFA7E8F53297907DCull,  // tao
    0x132AA45AE110FEDBull,  // torlan
    0x812159B63354BDF5ull,  // traileradvert
    0x95419D130DB9CFC8ull,  // trailerbaggage1
    0x5206C866C9A12887ull,  // trailerbaggage2
    0xC6046E50D9AAB079ull,  // trailerboats1
    0xB237161F01B3A9ADull,  // trailerboats2
    0x3D4C96A3B2BD14FEull,  // trailerboats3
    0x5E5E5958D4AD69D2ull,  // trailerboats4
    0xE9C20F736C4ECA84ull,  // trailerboats5
    0x8AB3B730A31FA764ull,  // trailerbox
    0x1AE7FB9402B19C09ull,  // trailercar
    0xC7D11853C8F8DDBDull,  // trailerfood
    0x4B07DB8965F39AB4ull,  // trailerfuel
    0x482842F930E9CB85ull,  // trailergenerator
    0x524EE43F28963650ull,  // trailergooseneck
    0xDB8CB92A4CBA3353ull,  // trailerjetfuel
    0x590D9A862B150F3Bull,  // trailerlivestock
    0xDDAEB6DEB3F0CBDAull,  // trailermotorbike
    0xFE29572E616C25ADull,  // trailers
    0x7D26ACDBD3BCB481ull,  // trailersmall
    0xFD51227D82ADB62Full,  // trailersmoker
    0x8FFF5E427EB5B1CEull,  // trailertip
    0x8970C692A0DAE75Cull,  // traileruld1
    0x15A062E3FD993486ull,  // traileruld2
    0x7B4E1D9F1CB85552ull,  // trailerwyman
    0xB93E52D4DD9036FFull,  // train
    0x2B33B0680B745963ull,  // traincar2
    0xC6886898E7AAE4AFull,  // tribike
    0x8BE72B3190F3264Eull,  // valkyrie
    0xD1AC77F0E14DBC67ull,  // volatus
    0x7F6580222551992Eull,  // wheelchair
    0x13BE53D008CE965Full,  // yakuruna
};
inline bool knownElectric(uint64_t model) { return std::find(std::begin(kElectric), std::end(kElectric), model) != std::end(kElectric); }
inline bool electricWithoutTank(uint64_t model) { return model && std::find(std::begin(kNoTank), std::end(kNoTank), model) == std::end(kNoTank); }

}  // namespace sp
