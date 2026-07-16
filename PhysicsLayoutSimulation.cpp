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
    if (particleBuffer_) glDeleteBuffers(1, &particleBuffer_);
    if (activeBuffer_)   glDeleteBuffers(1, &activeBuffer_);
    if (densityProgram_) glDeleteProgram(densityProgram_);
    if (forceProgram_)   glDeleteProgram(forceProgram_);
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

    densityProgram_ = CompileComputeFromFile("shaders/sph_density.glsl");
    if (!densityProgram_) return false;
    forceProgram_ = CompileComputeFromFile("shaders/sph_force.glsl");
    if (!forceProgram_) return false;

    glGenBuffers(1, &particleBuffer_);
    glGenBuffers(1, &activeBuffer_);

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

    // Debug case: everyone participates.
    std::vector<uint32_t> all(particleCount_);
    for (int i = 0; i < particleCount_; i++) all[i] = (uint32_t)i;
    UploadActive(all);

    Kick();
    printf("PhysicsLayoutSimulation: nudged %d particles (strength=%.1f)\n", particleCount_, strength);
}

void PhysicsLayoutSimulation::SetActiveSubset(const std::vector<int>& nodeIds) {
    if (!isSupported_) return;

    std::vector<uint32_t> slots;
    slots.reserve(nodeIds.size());
    for (int id : nodeIds) {
        int slot = GetParticleSlot(id);
        if (slot >= 0) slots.push_back((uint32_t)slot);
    }
    UploadActive(slots);
}

void PhysicsLayoutSimulation::UploadActive(const std::vector<uint32_t>& slots) {
    activeCount_ = (int)slots.size();
    if (activeCount_ == 0) return;

    glBindBuffer(GL_SHADER_STORAGE_BUFFER, activeBuffer_);
    size_t needed = slots.size() * sizeof(uint32_t);
    if (slots.size() > activeCapacity_) {
        activeCapacity_ = slots.size();
        glBufferData(GL_SHADER_STORAGE_BUFFER, needed, slots.data(), GL_DYNAMIC_DRAW);
    } else {
        glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, needed, slots.data());
    }
}

void PhysicsLayoutSimulation::Step(float dt) {
    if (!isSupported_ || settled_ || activeCount_ == 0) return;

    GLuint groups = ((GLuint)activeCount_ + 255) / 256;

    // Both passes read/write the same two SSBOs.
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, particleBuffer_);
    glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, activeBuffer_);

    // Pass 1: density + pressure. Must complete globally before forces read densities.
    glUseProgram(densityProgram_);
    glUniform1ui(glGetUniformLocation(densityProgram_, "numActive"),       (GLuint)activeCount_);
    glUniform1f (glGetUniformLocation(densityProgram_, "smoothingRadius"), smoothingRadius_);
    glUniform1f (glGetUniformLocation(densityProgram_, "particleMass"),    particleMass_);
    glUniform1f (glGetUniformLocation(densityProgram_, "gasConstant"),     gasConstant_);
    glUniform1f (glGetUniformLocation(densityProgram_, "restDensity"),     restDensity_);
    glDispatchCompute(groups, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

    // Pass 2: pressure + viscosity + home spring, then integrate.
    glUseProgram(forceProgram_);
    glUniform1ui(glGetUniformLocation(forceProgram_, "numActive"),       (GLuint)activeCount_);
    glUniform1f (glGetUniformLocation(forceProgram_, "dt"),              dt);
    glUniform1f (glGetUniformLocation(forceProgram_, "smoothingRadius"), smoothingRadius_);
    glUniform1f (glGetUniformLocation(forceProgram_, "particleMass"),    particleMass_);
    glUniform1f (glGetUniformLocation(forceProgram_, "viscosity"),       viscosity_);
    glUniform2f (glGetUniformLocation(forceProgram_, "homeStiffness"),   homeStiffnessX_, homeStiffnessY_);
    glUniform1f (glGetUniformLocation(forceProgram_, "damping"),         damping_);
    glUniform1f (glGetUniformLocation(forceProgram_, "maxSpeed"),        maxSpeed_);
    glDispatchCompute(groups, 1, 1);
    glMemoryBarrier(GL_SHADER_STORAGE_BARRIER_BIT);

    // Settle detection (still a fixed frame budget). Replaced by a GPU max-displacement
    // reduction in a later step now that settle time is data-dependent.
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
