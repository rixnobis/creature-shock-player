// What a mission loads, and the script language that makes the waves of the first one.
#include "stage.h"

namespace fly {
namespace {

FLY_VAR(Ptr<i32>, stackTop, 0x76c24);
constexpr u32 StackBase = 0xe64b0;

// Addresses the scripts can ask for by number.
using GlobalTable = u32[30];
FLY_VAR(GlobalTable, scriptGlobals, 0x76bac);
struct ShipGlobals {
    Ptr<Behaviour> player;
    Ptr<Object> ship;
    Ptr<Motion> motion;
    Ptr<Collider> collider;
    Ptr<i32> x, y, z;
    Ptr<i32> health;
};
FLY_VAR(ShipGlobals, shipGlobals, 0x76bc4);  // the entries from 6 on

constexpr Fn StepScript = address::stepScript, StepPattern = address::stepPattern, StepPatternRow = address::stepPatternRow;
constexpr u32 PatternName = 0x717e0, RowName = 0x717e8, ScriptName = 0x717c8;

// A word of an expression: the number of constants after it in byte 0, bit 8 set in the last word, an operator in
// byte 3. The constants are pushed before the operator of the next word works on them.
constexpr u32 LastWord = 0x100;

enum class Operator : u8 {
    False = 0x64,
    True = 0x65,
    Null = 0x66,
    One = 0x67,
    Time = 0x68,  // since the script's clock was started
    Nothing = 0x6e,
    Load = 0x6f,
    Global = 0x70,
    Variable = 0x71,  // the address of one of its own
    Equal = 0x78,
    Greater = 0x79,
    Less = 0x7a,
    NotEqual = 0x7b,
    GreaterEqual = 0x7c,
    LessEqual = 0x7d,
    Negate = 0x82,
    Add = 0x83,
    Subtract = 0x84,
    Multiply = 0x85,
    Divide = 0x86,
    BitNot = 0x8c,
    BitAnd = 0x8d,
    BitOr = 0x8e,
    BitXor = 0x8f,
    Not = 0x96,
    And = 0x97,
    Or = 0x98,
    AssetsLoaded = 0xa0,
    Random = 0xa1,  // between two limits
    Gone = 0xa2,    // a behaviour has ended
};

enum class Command : u8 {
    End = 0x00,
    Nothing = 0x01,
    Skip = 0x02,  // an expression
    Jump = 0x0a,
    JumpBy = 0x0b,
    If = 0x0c,
    Else = 0x0d,
    EndIf = 0x0e,
    While = 0x0f,
    EndWhile = 0x10,
    Repeat = 0x11,
    Until = 0x12,
    Times = 0x13,
    EndTimes = 0x14,
    Call = 0x15,
    CallInto = 0x16,  // and keep the result
    Start = 0x17,     // another script
    StartChild = 0x18,
    StartInto = 0x19,
    StartChildInto = 0x1a,
    Pause = 0x1e,  // until the next frame
    Wait = 0x1f,
    WaitUntil = 0x20,
    WaitFor = 0x21,
    ResetTime = 0x22,
    LoadAssets = 0x28,
    FreeAssets = 0x29,
    Assign = 0x32,
};

i32 argumentCount(u32 word) { return (word & 0xffffff) >> 8; }

i32 pop() {
    stackTop.a -= 4;
    return *stackTop;
}
void push(i32 value) {
    i32* slot = stackTop;
    stackTop.a += 4;
    *slot = value;
}

template <class F>
void combine(F operation) {
    i32 right = pop();
    i32 left = pop();
    push(operation(left, right));
}

void apply(Script* script, Operator op) {
    switch (op) {
        case Operator::False:
        case Operator::Null: push(0); break;
        case Operator::True:
        case Operator::One: push(1); break;
        case Operator::Time: push(now - script->time); break;
        case Operator::Load: push(at<i32>(pop())); break;
        case Operator::Global: push(scriptGlobals[pop()]); break;
        case Operator::Variable: push(addressOf(script->variables) + pop() * 4); break;

        case Operator::Equal: combine([](i32 a, i32 b) { return a == b; }); break;
        case Operator::Greater: combine([](i32 a, i32 b) { return a > b; }); break;
        case Operator::Less: combine([](i32 a, i32 b) { return a < b; }); break;
        case Operator::NotEqual: combine([](i32 a, i32 b) { return a != b; }); break;
        case Operator::GreaterEqual: combine([](i32 a, i32 b) { return a >= b; }); break;
        case Operator::LessEqual: combine([](i32 a, i32 b) { return a <= b; }); break;

        case Operator::Negate: push(-pop()); break;
        case Operator::Add: combine([](i32 a, i32 b) { return a + b; }); break;
        case Operator::Subtract: combine([](i32 a, i32 b) { return a - b; }); break;
        case Operator::Multiply: combine([](i32 a, i32 b) { return a * b; }); break;
        case Operator::Divide: {
            // By zero: the dividend stays where it is.
            i32 divisor = pop();
            if (divisor) push(pop() / divisor);
            break;
        }

        case Operator::BitNot: push(~pop()); break;
        case Operator::BitAnd: combine([](i32 a, i32 b) { return a & b; }); break;
        case Operator::BitOr: combine([](i32 a, i32 b) { return a | b; }); break;
        case Operator::BitXor: combine([](i32 a, i32 b) { return a ^ b; }); break;

        case Operator::Not: push(pop() == 0); break;
        // These two leave the left operand on the stack when the right one decides. The game's scripts get away
        // with it, as the result lies on top.
        case Operator::And: push(pop() && pop()); break;
        case Operator::Or: push(pop() || pop()); break;

        case Operator::AssetsLoaded: push(assetsLoaded(assetOwner, &at<Asset>(pop()))); break;
        case Operator::Random: {
            i32 high = pop();
            i32 low = pop();
            i32 part = random() & 0xfff;
            push(low + ((high - low) * part >> 12));
            break;
        }
        case Operator::Gone: push(at<Behaviour>(pop()).flags & 1); break;
        case Operator::Nothing: break;
    }
}

// Skips the commands up to the end of the block that begins here, and the end itself.
void skipBlock(Script* script, Ptr<u32>* at) {
    for (i32 depth = 1; depth;) depth = skipCommand(script, at, depth);
}

i32 callFunction(Script* script, Ptr<u32>* at, i32 count) {
    u32 function = evaluate(script, at);
    u32 arguments[32] = {};
    for (i32 i = 0; i < count; i++) arguments[i] = evaluate(script, at);
    return callAddress(function, Regs{{0, 0, 0, 0}, arguments});
}

// Waits until the script's clock has reached a time. True: not yet. The command is run again every frame; the time
// is worked out the first time only.
bool waiting(Script* script, Ptr<u32>* at, bool fromNow) {
    if (script->state != 1) {
        i32 until = evaluate(script, at);
        if (fromNow) until += now - script->time;
        script->until = until;
        script->state = 1;
        return true;
    }
    if (now - script->time < script->until) return true;
    skipExpression(script, at);
    script->state = 0;
    return false;
}

}  // namespace

// ---- Assets ----

void loadAssets(i32, const Asset* list) {
    for (const Asset* a = list + 1; a->kind; a++) {
        loadAsset(a);
        markLoaded(a);  // marks it as loaded
    }
}

void freeAssets(i32, const Asset* list) {
    for (const Asset* a = list + 1; a->kind; a++) unloadAsset(a);
}

// Everything is loaded at once, so there is never anything to wait for.
bool assetsLoaded(i32, const Asset*) { return true; }
bool assetsComplete(i32, const Asset*) { return true; }

// ---- Scripts ----

void setScriptGlobals() {
    shipGlobals.player = player;
    shipGlobals.ship = ship;
    shipGlobals.motion = ship->motion;
    shipGlobals.collider = ship->colliders;
    shipGlobals.x = &ship->world.x;
    shipGlobals.y = &ship->world.y;
    shipGlobals.z = &ship->world.z;
    shipGlobals.health = &ship->colliders->health;
}

Script* startScript(Behaviour* parent, u32* commands) {
    Script* script = static_cast<Script*>(newBehaviour(StepScript, u32(sizeof(Script)), 0));
    memcpy(script->name, mem + ScriptName, 7);
    script->at = commands;
    script->time = now;
    link(parent ? listOf(parent->children) : &behaviours, &script->node);
    return script;
}

void skipExpression(Script*, Ptr<u32>* at) {
    u32 word = (*at)[-1];
    do {
        at->a += 4 * (word & 0xff);
        word = **at;
        at->a += 4;
    } while (!(word & LastWord));
}

// The word before `at` is the command itself: like any other word it says how many constants follow it.
i32 evaluate(Script* script, Ptr<u32>* at) {
    stackTop.a = StackBase;
    u32 word = (*at)[-1];
    do {
        for (u32 i = word & 0xff; i; i--) {
            push(**at);
            at->a += 4;
        }
        word = **at;
        at->a += 4;
        apply(script, Operator(word >> 24));
    } while (!(word & LastWord));
    return stackTop.a > StackBase ? pop() : 0;
}

// Steps over one command without running it, and returns how many blocks deep the next one is.
i32 skipCommand(Script* script, Ptr<u32>* at, i32 depth) {
    u32 word = **at;
    at->a += 4;
    i32 expressions = 0;
    switch (Command(word >> 24)) {
        case Command::If:
        case Command::While:
        case Command::Times:
            expressions = 1;
            depth++;
            break;
        case Command::Repeat: depth++; break;
        case Command::Until:
            expressions = 1;
            depth--;
            break;
        case Command::EndIf:
        case Command::EndWhile:
        case Command::EndTimes: depth--; break;
        case Command::Else:
            if (depth == 1) depth = 0;
            break;

        case Command::Call: expressions = 1 + argumentCount(word); break;
        case Command::CallInto: expressions = 2 + argumentCount(word); break;
        case Command::StartInto:
        case Command::StartChildInto:
        case Command::Assign: expressions = 2; break;
        case Command::Skip:
        case Command::Jump:
        case Command::JumpBy:
        case Command::Start:
        case Command::StartChild:
        case Command::Wait:
        case Command::WaitUntil:
        case Command::WaitFor:
        case Command::LoadAssets:
        case Command::FreeAssets: expressions = 1; break;
        case Command::End:
        case Command::Nothing:
        case Command::Pause:
        case Command::ResetTime: break;
    }
    while (expressions-- > 0) skipExpression(script, at);
    return depth;
}

// Runs one command. True: enough for this frame.
bool runCommand(Script* script) {
    Ptr<u32> at = script->at;
    u32 word = *at;
    at.a += 4;
    switch (Command(word >> 24)) {
        case Command::End: startDying(script); return true;
        case Command::Skip: skipExpression(script, &at); break;
        case Command::Jump: at.a = evaluate(script, &at); break;
        case Command::JumpBy: {  // counted in words from this command
            u32 here = script->at.a;
            at.a = here + 4 * evaluate(script, &at);
            break;
        }

        case Command::If:
            if (!evaluate(script, &at)) skipBlock(script, &at);
            break;
        case Command::Else: skipBlock(script, &at); break;  // comes here from the part before it

        case Command::While:
            if (evaluate(script, &at))
                script->mark = script->at;
            else
                skipBlock(script, &at);
            break;
        case Command::EndWhile: at = script->mark; break;
        case Command::Repeat: script->mark = at; break;
        case Command::Until:
            if (!evaluate(script, &at)) at = script->mark;
            break;
        case Command::Times:
            script->rounds = evaluate(script, &at);
            if (script->rounds)
                script->mark = at;
            else
                skipBlock(script, &at);
            break;
        case Command::EndTimes:
            if (--script->rounds) at = script->mark;
            break;

        case Command::Call: callFunction(script, &at, argumentCount(word)); break;
        case Command::CallInto: {
            i32& result = fly::at<i32>(evaluate(script, &at));
            result = callFunction(script, &at, argumentCount(word));
            break;
        }
        case Command::Start: startScript(nullptr, &fly::at<u32>(evaluate(script, &at))); break;
        case Command::StartChild: startScript(script, &fly::at<u32>(evaluate(script, &at))); break;
        case Command::StartInto:
        case Command::StartChildInto: {
            Behaviour* parent = Command(word >> 24) == Command::StartChildInto ? script : nullptr;
            u32& result = fly::at<u32>(evaluate(script, &at));
            result = addressOf(startScript(parent, &fly::at<u32>(evaluate(script, &at))));
            break;
        }

        case Command::Pause: script->at = at; return true;
        case Command::Wait:
            if (waiting(script, &at, true)) return true;
            break;
        case Command::WaitUntil:
            if (waiting(script, &at, false)) return true;
            break;
        case Command::WaitFor:
            script->state = 1;
            if (!evaluate(script, &at)) return true;
            script->state = 0;
            break;
        case Command::ResetTime: script->time = now; break;

        case Command::LoadAssets: loadAssets(assetOwner, &fly::at<Asset>(evaluate(script, &at))); break;
        case Command::FreeAssets: freeAssets(assetOwner, &fly::at<Asset>(evaluate(script, &at))); break;
        case Command::Assign: {
            i32& variable = fly::at<i32>(evaluate(script, &at));
            variable = evaluate(script, &at);
            break;
        }
        case Command::EndIf:
        case Command::Nothing: break;
    }
    script->at = at;
    return false;
}

void stepScript(Script* script) {
    while (!runCommand(script)) {}
    runBehaviours(script->children);
}

// ---- Patterns ----

PatternPlayer* makePattern(Pattern* pattern) {
    PatternPlayer* player = static_cast<PatternPlayer*>(newBehaviour(StepPattern, u32(sizeof(PatternPlayer)), 0));
    if (!player) return nullptr;
    memcpy(player->name, mem + PatternName, 8);
    player->pattern = pattern;
    if (pattern->assets) loadAssets(assetOwner, pattern->assets);
    return player;
}

void stepPattern(PatternPlayer* player) {
    Pattern* pattern = player->pattern;
    if (player->state == 0) {
        if (pattern->assets && !assetsLoaded(assetOwner, pattern->assets)) return;
        player->next = now + pattern->delay;
        player->end = now + pattern->duration;
        player->state = 1;
    }
    runBehaviours(player->children);

    u32& alive = player->unknown18;
    if (now - player->end < 0) {
        if (now - player->next < 0 || alive >= pattern->most) return;
        Behaviour* made = call<Behaviour*>(pattern->make, player, 0, pattern);
        if (!made) return;
        alive++;
        made->object->liveCount = reinterpret_cast<i32*>(&alive);
        player->next = now + player->pattern->interval;
    } else if (alive == 0) {
        if (pattern->assets) freeAssets(assetOwner, pattern->assets);
        startDying(player);
    }
}

PatternRow* makePatternRow(Pattern* first) {
    PatternRow* row = static_cast<PatternRow*>(newBehaviour(StepPatternRow, u32(sizeof(PatternRow)), 0));
    if (!row) return nullptr;
    memcpy(row->name, mem + RowName, 6);
    row->pattern = first;
    row->first = first;
    if (first->assets) loadAssets(assetOwner, first->assets);
    return row;
}

// Starts the next pattern when the one before has ended, and the first again after the last.
void stepPatternRow(PatternRow* row) {
    runBehaviours(row->children);
    if (row->children) return;

    bool again = !row->pattern->make;
    if (again) row->pattern = row->first;
    PatternPlayer* player = makePattern(row->pattern);
    if (!player) return;
    link(listOf(row->children), &player->node);
    row->pattern = row->pattern.get() + 1;
    if (!again && row->pattern->assets) loadAssets(assetOwner, row->pattern->assets);
}

}  // namespace fly
