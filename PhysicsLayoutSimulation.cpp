#include "PhysicsLayoutSimulation.h"
#include <cstdio>
#include <cmath>
#include <fstream>
#include <sstream>

#ifndef GL_COMPUTE_SHADER
#define GL_COMPUTE_SHADER 0x91B9
#endif
#ifndef GL_SHADER_STORAGE_BUFFER
#define GL_SHADER_STORAGE_BUFFER 0x90D2
#endif
#ifndef GL_SHADER_STORAGE_BARRIER_BIT
#define GL_SHADER_STORAGE_BARRIER_BIT 0x00002000
#endif

PhysicsLayoutSimulation::~PhysicsLayoutSimulation() {
    if (particleBuffer_)   glDeleteBuffers(1, &particleBuffer_);
    if (integrateProgram_) glDeleteProgram(integrateProgram_);
}

GLuint PhysicsLayoutSimulation::CompileComputeFromFile(const char* path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        printf("ERROR: PhysicsLayoutSimulation: cannot open shader '%s'\n", path);
        return 0;
    }
    std::stringstream ss;
    ss << file.rdbuf();
    std::string src = ss.str();
    const char* csrc = src.c_str();

    GLuint shader = glCreateShader(GL_COMPUTE_SHADER);
    glShaderSource(shader, 1, &csrc, nullptr);
    glCompileShader(shader);
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        printf("ERROR: PhysicsLayoutSimulation: compile failed '%s':\n%s\n", path, log);
        glDeleteShader(shader);
        return 0;
    }

    GLuint program = glCreateProgram();
    glAttachShader(program, shader);
    glLinkProgram(program);
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    glDeleteShader(shader);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(program, sizeof(log), nullptr, log);
        printf("ERROR: PhysicsLayoutSimulation: link failed '%s':\n%s\n", path, log);
        glDeleteProgram(program);
        return 0;
    }
    return program;
}

bool PhysicsLayoutSimulation::Initialize() {
    if (!glDispatchCompute || !glBindBufferBase || !glMemoryBarrier) {
        printf("ERROR: PhysicsLayoutSimulation requires GL 4.3+ compute functions\n");
        return false;
    }

    integrateProgram_ = CompileComputeFromFile("shaders/sph_integrate.glsl");
    if (!integrateProgram_) return false;

    glGenBuffers(1, &particleBuffer_);

    isSupported_ = true;
    printf("PhysicsLayoutSimulation: initialized\n");
    return true;
}

int PhysicsLayoutSimulation::GetParticleSlot(int nodeId) const {
    auto it = slotById_.find(nodeId);
    return (it != slotById_.end()) ? it->second : -1;
}

void PhysicsLayoutSimulation::SeedFromLayout(const std::map<int, ImVec2>& nodePositions,
                                             const std::map<int, ImVec2>& nodeSizes) {
    if (!isSupported_) return;

    slotById_.clear();
    idBySlot_.clear();
    idBySlot_.reserve(nodePositions.size());

    std::vector<Particle> particles;
    particles.reserve(nodePositions.size());

    for (const auto& [id, pos] : nodePositions) {
        // Skip dummy nodes (negative ids): routing waypoints, not physical particles.
        if (id < 0) continue;

        int slot = (int)particles.size();
        slotById_[id] = slot;
        idBySlot_.push_back(id);

        ImVec2 size(150.0f, 50.0f);
        auto sit = nodeSizes.find(id);
        if (sit != nodeSizes.end()) size = sit->second;

        Particle p{};
        p.pos      = pos;
        p.vel      = ImVec2(0.0f, 0.0f);
        p.home     = pos;
        p.halfSize = ImVec2(size.x * 0.5f, size.y * 0.5f);
        p.density  = 0.0f;
        p.pressure = 0.0f;
        p.flags    = PARTICLE_ACTIVE;
        p._pad     = 0.0f;
        particles.push_back(p);
    }

    particleCount_ = (int)particles.size();

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, particleBuffer_);
    size_t needed = particles.size() * sizeof(Particle);
    if (particles.size() > particleCapacity_) {
        particleCapacity_ = particles.size();
        glBufferData(GL_SHADER_STORAGE_BUFFER, needed, particles.data(), GL_DYNAMIC_DRAW);
    } else {
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, needed, particles.data());
    }

    // Fresh seed sits exactly on home (zero displacement) -> settled until something kicks it.
    settled_ = true;
    printf("PhysicsLayoutSimulation: seeded %d particles\n", particleCount_);
}

void PhysicsLayoutSimulation::NudgeAll(float strength) {
    if (!isSupported_ || particleCount_ == 0) return;

    std::vector<Particle> particles(particleCount_);
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, particleBuffer_);
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                       particleCount_ * sizeof(Particle), particles.data());

    // Deterministic per-slot pseudo-random impulse (no Math.random needed for reproducibility).
    for (int i = 0; i < particleCount_; i++) {
        uint32_t h = (uint32_t)i * 2654435761u;   // Knuth multiplicative hash
        float ang = (float)(h & 0xFFFF) / 65535.0f * 6.2831853f;
        particles[i].vel.x += strength * cosf(ang);
        particles[i].vel.y += strength * sinf(ang);
    }

    glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0,
                    particleCount_ * sizeof(Particle), particles.data());
    Kick();
    printf("PhysicsLayoutSimulation: nudged %d particles (strength=%.1f)\n", particleCount_, strength);
}

void PhysicsLayoutSimulation::Step(float dt) {
    if (!isSupported_ || settled_ || particleCount_ == 0) return;

    glUseProgram(integrateProgram_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, particleBuffer_);

    glUniform1ui(glGetUniformLocation(integrateProgram_, "numParticles"), (GLuint)particleCount_);
    glUniform1f (glGetUniformLocation(integrateProgram_, "dt"), dt);
    glUniform2f (glGetUniformLocation(integrateProgram_, "homeStiffness"), homeStiffnessX_, homeStiffnessY_);
    glUniform1f (glGetUniformLocation(integrateProgram_, "damping"), damping_);

    GLuint groups = ((GLuint)particleCount_ + 255) / 256;
    glDispatchCompute(groups, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

    // Settle detection (skeleton): fixed frame budget. Replaced by a GPU max-displacement
    // reduction once neighbor forces make settle time data-dependent.
    if (++framesSinceKick_ > 240) settled_ = true;
}

ImVec2 PhysicsLayoutSimulation::GetParticlePosition(int nodeId) const {
    int slot = GetParticleSlot(nodeId);
    if (slot < 0) return ImVec2(0.0f, 0.0f);

    Particle p{};
    glBindBuffer(GL_SHADER_STORAGE_BUFFER, particleBuffer_);
    // glGetBufferSubData is available via GLFunctions.
    glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, slot * sizeof(Particle), sizeof(Particle), &p);
    return p.pos;
}
