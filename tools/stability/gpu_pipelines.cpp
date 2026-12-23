/* Pipelines noted by one run and made ahead by the next (Direct3D 12 and
 * Vulkan): objects appeared late in every run while each was made anew. */
#undef NDEBUG
#include <cassert>
#include "../../../xboxrecomp_fork/src/kernel/nv2a_gfx_pipelines.h"

struct Part : gfx::Object {};
struct Code : gfx::Object {};
struct Record {
    uint64_t hash;
    struct { uint64_t input, pixel, geometry; } key;
    uint32_t state, unused;
};
using Notes = gfx::PipelineNotes<Record, Part, Code>;

static std::wstring directory;
static std::vector<uint64_t> made;

static void open(Notes &notes)
{
    made.clear();
    notes.open(directory.c_str(), L"test", "TEST",
               [](const Record &r, const gfx::Ref<Part> &input, const gfx::Ref<Code> &pixel, const gfx::Ref<Code> &geometry) {
                   assert((bool)input == (r.key.input != 0) && (bool)pixel == (r.key.pixel != 0) &&
                          (bool)geometry == (r.key.geometry != 0) && r.state == r.hash * 3);
                   made.push_back(r.hash);
               });
}

static Record record(uint64_t hash, uint64_t input, uint64_t pixel, uint64_t geometry)
{
    return {hash, {input, pixel, geometry}, (uint32_t)hash * 3, 0};
}

static void test_notes()
{
    wchar_t folder[MAX_PATH], module[MAX_PATH];
    GetCurrentDirectoryW(MAX_PATH, folder);
    directory = folder;
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    std::wstring file = module;
    file = file.substr(0, file.find_last_of(L'.')) + L".test.pipelines";
    DeleteFileW(file.c_str());
    auto input = gfx::Ref<Part>::adopt(new Part()), other_input = gfx::Ref<Part>::adopt(new Part());
    auto pixel = gfx::Ref<Code>::adopt(new Code()), geometry = gfx::Ref<Code>::adopt(new Code());
    {
        Notes first;
        open(first);
        first.arrived(10, input);
        first.arrived(20, pixel);
        assert(made.empty());   /* nothing noted yet */
        first.note(record(1, 10, 20, 0));
        first.note(record(2, 11, 20, 0));
        first.note(record(3, 10, 0, 0));     /* depth only */
        first.note(record(4, 10, 20, 30));
        first.note(record(1, 10, 20, 0));    /* used again */
    }
    /* A damaged record is passed over, those after it kept. */
    FILE *f = _wfopen(file.c_str(), L"r+b");
    assert(f);
    std::fseek(f, 0, SEEK_END);
    long size = std::ftell(f) / 5;
    std::fseek(f, size + size / 2, SEEK_SET);
    std::fputc(0xA5, f);
    std::fclose(f);
    {
        Notes next;
        open(next);
        next.arrived(20, pixel);
        assert(made.empty());   /* each waits for the last of its shaders */
        next.arrived(11, other_input);
        assert(made.empty());   /* the damaged one's */
        next.arrived(10, input);
        std::sort(made.begin(), made.end());
        assert((made == std::vector<uint64_t>{1, 3}));
        next.arrived(10, input);   /* the same shader created again */
        next.arrived(30, geometry);
        assert((made == std::vector<uint64_t>{1, 3, 4}));
    }
    _putenv_s("RECOMP_PIPELINE_PRELOAD", "0");
    {
        Notes off;
        open(off);
        off.arrived(20, pixel);
        off.arrived(10, input);
        assert(made.empty());
    }
    _putenv_s("RECOMP_PIPELINE_PRELOAD", "");
    DeleteFileW(file.c_str());
    puts("PASS: the last run's pipelines are made as their shaders load; damaged notes are passed over");
}

static std::mutex gate;
static std::vector<uint64_t> order;
struct Job {
    uint64_t hash = 0;
    /* A while each, as a compile takes: with none, a worker the system set
     * aside between taking a job and noting it here was overtaken by dozens. */
    void make()
    {
        { std::lock_guard<std::mutex> hold(gate); order.push_back(hash); }
        Sleep(10);
    }
};

static void test_threads()
{
    using Turn = gfx::PipelineTurn;
    auto &threads = *new gfx::PipelineThreads<Job>();   /* its threads outlive it */
    auto job = [](uint64_t hash) { std::unique_ptr<Job> j(new Job()); j->hash = hash; return j; };
    std::vector<std::unique_ptr<Job>> done;
    {
        std::lock_guard<std::mutex> hold(gate);   /* every worker stops in its first */
        for (uint64_t i = 1; i <= 40; i++) assert(threads.add(job(i), Turn::Ahead));
        for (uint64_t i = 61; i <= 80; i++) assert(threads.add(job(i), Turn::StandIn));
        assert(!threads.add(job(40), Turn::Wanted));     /* never twice */
        assert(threads.want(40) && !threads.want(41));
        assert(threads.add(job(50), Turn::Wanted));
        Sleep(50);
    }
    for (int i = 0; i < 2500 && done.size() < 61; i++) { threads.take(done); Sleep(2); }
    assert(done.size() == 61 && order.size() == 61);
    /* What a draw waits for comes before what is only made ahead: after at
     * most the one each of the (up to six) workers had begun, and those they
     * took next. A stand-in comes after the first and before the second. */
    auto place = [](uint64_t hash) { return std::find(order.begin(), order.end(), hash) - order.begin(); };
    assert(place(40) < 13 && place(50) < 13);
    assert(place(50) < place(80) && place(80) < place(39));
    assert(!threads.want(40));   /* handed over: no longer in hand */
    puts("PASS: a pipeline a draw waits for is made first, a stand-in's next, and none twice");
}

int main() { test_notes(); test_threads(); return 0; }
