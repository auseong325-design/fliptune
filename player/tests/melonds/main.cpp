#include "Args.h"
#include "DSi.h"
#include "NDSCart.h"
#ifdef TEST_PICO
#include "usb_cart.h"
#include "usb_link_cart.h"
#endif
#include <cstdio>
#include <cstdlib>
#include <string>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

#ifdef TEST_WIFI_ADDRESS
#include "wifi_bridge.h"
#endif

using namespace melonDS;
namespace fs = std::filesystem;

static std::vector<u8> read(const fs::path& name)
{
    std::ifstream f(name,std::ios::binary);
    if (!f) throw std::runtime_error("missing input file");
    return {std::istreambuf_iterator<char>(f),std::istreambuf_iterator<char>()};
}

int main(int argc,char** argv)
{
#ifdef TEST_WIFI_ADDRESS
    WifiBridge bridge;
#endif
    if (argc!=2) return 2;
    std::string mode=argv[1];
    bool use_slot=mode=="slot";
#ifdef TEST_PICO
    // broken: the cartridge stops in the middle of a session.
    // spent: it was started three times since it got power.
    // link: a host for the linked speaker, with its remote and volume.
    // desk: the same for a player that started from the internal SD card.
    bool desk=mode=="desk",link=mode=="link" || desk;
    bool speaker=mode=="speaker" || mode=="broken" || mode=="spent" || link;
    bool cache=mode=="cache";
    bool usb=speaker || cache || mode=="monitor";
    if (!usb && !use_slot && mode!="sd") return 2;
#else
    constexpr bool speaker=false,cache=false,desk=false;
    bool bare=mode=="bare";     // no card at all
    if (!use_slot && !bare && mode!="sd") return 2;
#endif
    auto rom=read("dsi_music.nds");
    // Use the core's built-in NTR and TWL FreeBIOS and generated firmware.
    // No firmware files or NAND. The bootstrap fixture supplies argv to
    // the loader only. For the legacy mic fixture, let DirectBoot select
    // DS touch hardware by clearing the flag on the in-memory header.
    const bool legacy=std::getenv("FLIPTUNE_TSC");
    if (legacy) rom.at(0x1bf) &= ~1u;
    DSiArgs cfg;
    cfg.JIT=std::nullopt;
    *cfg.ARM7iBIOS=FreeBIOSGetTwlArm7();
    *cfg.ARM9iBIOS=FreeBIOSGetTwlArm9();
    cfg.Firmware=Firmware(1);
    NDSCart::NDSCartArgs args;
    // Opt in to a sparse 32 GB FAT32 card for compatibility tests. The
    // usual short tests keep the small FAT16 card for comparison.
    u64 card_size=std::getenv("FLIPTUNE_SD32") ? 32000000000ULL : 256u<<20;
#if defined(TEST_BOOTSTRAP) || defined(TEST_TWILIGHT)
    if (const char *bytes=std::getenv("FLIPTUNE_SD_BYTES"))
    {
        card_size=std::strtoull(bytes,nullptr,10);
        if (card_size<(128u<<20) || card_size>(128ULL<<30) || (card_size & 511)) return 3;
    }
#endif
    if (use_slot) args.SDCard=FATStorageArgs{"slot.img",card_size,false,"sd"};
#ifndef TEST_PICO
    else if (bare) ;
#endif
    else if (desk || (!speaker && !cache)) cfg.DSiSDCard.emplace("card.img",card_size,false,"sd");
    auto cart=NDSCart::ParseROM(rom.data(),rom.size(),nullptr,std::move(args));
    if (!cart || !(cart->GetHeader().UnitCode&2) ||
        cart->Type()!=NDSCart::Homebrew) return 3;
    auto console=std::make_unique<DSi>(std::move(cfg),nullptr);
    console->Reset();
#ifdef TEST_PICO
    TestUsbCart *pico=nullptr;
    if (usb)
    {
        // The cartridge the player was started from serves files outside a
        // session. The monitor run plays from the internal SD instead, and
        // its USB host abandons the first enumeration.
        auto test=link?std::make_unique<TestLinkCart>(*cart):
                       std::make_unique<TestUsbCart>(*cart,speaker,mode=="monitor");
        if ((cache || speaker) && !desk) test->attachSongCard();
        if (mode=="spent") test->spent();
        if (mode=="broken") test->breakAfter(2000);
        pico=test.get();
        cart=std::move(test);
    }
#endif
    console->SetNDSCart(std::move(cart));
    console->NDS::SetupDirectBoot("dsi_music.nds");
    // DSi reset holds the DS pen line low. SetMode alone leaves it
    // pressed, so a script's very first tap would not have a down edge.
    if (legacy) console->ReleaseScreen();
#ifdef TEST_STARTUP
    // Model missing and stale argv without changing the cartridge firmware
    // or any file on the card. The first instruction runs after this.
    if (const char *path=std::getenv("FLIPTUNE_ARGV"))
    {
        const std::string text(path);
        if (text.size()>511) return 3;
        constexpr u32 base=0x02ffc000;
        for (unsigned i=0;i<=text.size();++i) console->ARM9Write8(base+i,text[i]);
        console->ARM9Write32(0x02fffe70,text.empty()?0:0x5f617267);
        console->ARM9Write32(0x02fffe74,base);
        console->ARM9Write32(0x02fffe78,text.size()+1);
    }
    if (std::getenv("FLIPTUNE_COLD"))
        console->SCFG_EXT[1]=(console->SCFG_EXT[1] | (1u<<31)) & ~((1u<<18) | (1u<<16));
    const bool mask_sd=std::getenv("FLIPTUNE_NO_SDIRQ");
#endif
#if defined(TEST_STARTUP) || defined(TEST_TWILIGHT)
    // A locked DSiWare hand-off can keep WRAM-A at 037c0000 instead of
    // the ROM header's 03000000. Leave NDMA and SD interrupts intact.
    if (std::getenv("FLIPTUNE_HIGH_WRAM"))
    {
        console->MapNWRAMRange(1, 0, 0x080037c0);
        console->SCFG_EXT[1]=(console->SCFG_EXT[1] | (1u<<18)) & ~(1u<<31);
    }
#endif
    // Model a loader that enabled the card but locked SCFG without NDMA.
    // Only change the initial hardware state, before either CPU runs.
    if (std::getenv("FLIPTUNE_LOCKED"))
        console->SCFG_EXT[1]=(console->SCFG_EXT[1] | (1u<<18)) & ~((1u<<31) | (1u<<16));
    // Test a device that supplies no microphone samples on the first
    // attempt. Only the test harness can restore the masked register.
    const bool retry_mic=std::getenv("FLIPTUNE_MIC_RETRY");
    if (retry_mic)
        console->SCFG_EXT[1]=(console->SCFG_EXT[1] | (1u<<18)) & ~((1u<<31) | (1u<<20));
#if defined(TEST_BOOTSTRAP) || defined(TEST_TWILIGHT)
    // CartHomebrew only supplies argv for fat:/. For this SD launcher
    // model the hand-off from a menu before the first instruction runs.
    console->SCFG_EXT[1] |= 1u<<18;
    // Menu launch on a locked ARM7 can still use its already-enabled
    // NDMA, although the player's view of SCFG is all zeroes.
    if (std::getenv("FLIPTUNE_MENU_LOCKED"))
        console->SCFG_EXT[1] &= ~(1u<<31);
#ifdef TEST_TWILIGHT
    constexpr char path[]="sd:/_nds/TWiLightMenu/dsimenu.srldr";
#else
    constexpr char path[]="sd:/_nds/nds-bootstrap-hb-release.nds";
#endif
    constexpr u32 base=0x02ffc000;
    for (unsigned i=0;i<sizeof(path);++i) console->ARM9Write8(base+i,path[i]);
    console->ARM9Write32(0x02fffe70,0x5f617267);
    console->ARM9Write32(0x02fffe74,base);
    console->ARM9Write32(0x02fffe78,sizeof(path));
#endif
    console->Start();
#ifdef TEST_PICO
    if (pico) pico->host(*console);
#endif
    // Without this file it is the first of January 2000, as with an empty battery.
    if (int y,m,d,h; std::ifstream("clock.txt")>>y>>m>>d>>h) console->RTC.SetDateTime(y,m,d,h,0,0);
    std::ofstream pcm("out.s16",std::ios::binary);
    std::ofstream timing("frames.txt");
    std::ifstream sequence("sequence.txt");
    // The volume buttons (bits 12 and 13 of the pad) belong to the power
    // chip, which moves the level of the amplifier by itself.
    auto power=console->I2C.GetBPTWL();
    if (int level; std::ifstream("amplifier.txt")>>level) power->SetVolumeLevel(level);
    std::ofstream amplifier("levels.txt");
    // Frames after which a test wants to look at the main memory.
    std::vector<int> dumps;
    for (std::ifstream list("memory.txt"); int(list.peek())!=EOF;)
    {
        int at;
        if (!(list>>at)) break;
        dumps.push_back(at);
    }
    // The picture at the start is the business of test_opening.py. For every
    // other test B ends it, and the frames count from where the player comes
    // up in as many of them as it did without a picture.
    const int lead=std::getenv("OPENING")?0:19;
    for (int i=0;i<lead;i++)
    {
        console->SetKeyMask(0xFFFu ^ (i>=12 && i<16 ? 2 : 0));
        console->RunFrame();
        s16 out[4096];
        console->SPU.ReadOutput(out,2048);
    }
    int pad, lid, x, y, capture, before=0;
    int frames=0, total=0;
    bool closed=false, touched=false;
    while (sequence >> pad >> lid >> x >> y >> capture)
    {
        if (!console->IsRunning() || frames>=72000 || (pad & ~0x3fff) || x>=256 || y>=192)
            return 4;
#ifdef TEST_WIFI_ADDRESS
        if (bridge.tick(*console,pad,frames,capture))
        {
            sequence.setstate(std::ios::eofbit);
            break;
        }
#endif
        if (retry_mic && frames==670) console->SCFG_EXT[1] |= 1u<<20;
        console->SetKeyMask(0xFFFu ^ (pad&0xfff));
        for (int key=0;key<2;key++)
        {
            u32 button=key?DSi_BPTWL::volumeKey_Down:DSi_BPTWL::volumeKey_Up;
            bool held=pad>>(12+key)&1;
            if (held && !(before>>(12+key)&1)) power->SetVolumeSwitchHeld(button);
            if (!held && before>>(12+key)&1) power->SetVolumeSwitchReleased(button);
        }
        before=pad;
        power->ProcessVolumeSwitchInput((lead+frames)/59.8261);
        if (lid!=closed)
        {
            closed=lid!=0;
            console->SetLidClosed(closed);
        }
        if (x>=0) console->TouchScreen(x,y);
        else if (touched) console->ReleaseScreen();
        touched=x>=0;
#ifdef TEST_STARTUP
        // Stop delivering SD interrupts once the ARM7 has initialised.
        if (mask_sd) console->ARM7Write32(0x04000218,console->IE2 & ~(1u<<IRQ2_DSi_SDMMC));
#endif
        console->RunFrame();
        s16 out[4096];
        int n=console->SPU.ReadOutput(out,2048);
        if (n<=0 || n>2048) return 6;
        pcm.write((char*)out,4*n);
        total+=n;
        timing << total << "\n";
        amplifier << int(power->GetVolumeLevel()) << "\n";
        if (capture)
        {
            void *screens[2];
            if (!console->GPU.GetFramebuffers(&screens[0],&screens[1])) return 5;
            std::ofstream pixels("shot-"+std::to_string(frames)+".raw",std::ios::binary);
            for (auto screen:screens) pixels.write((char*)screen,256*192*4);
            pixels.close();
            if (!pixels) return 7;
        }
        if (std::find(dumps.begin(),dumps.end(),frames)!=dumps.end())
            std::ofstream("memory-"+std::to_string(frames)+".bin",std::ios::binary).write((char*)console->MainRAM,16<<20);
        frames++;
    }
#ifdef TEST_PICO
    if (pico) pico->finish();
#endif
    console->Stop(Platform::StopReason::External);
    std::fprintf(stderr,"frames=%d samples=%d\n",frames,total);
    pcm.close();
    timing.close();
    return sequence.eof() && frames>0 && pcm && timing ? 0 : 8;
}
