#pragma once
#include "View.hpp"
#include "Irradiance.h"
#include "Metrics.hpp"
#include <QuartzCore/QuartzCore.hpp>
#include <filesystem>
#include <memory>
#include <span>
namespace autodromo {
class Renderer {
public:
    Renderer(MTL::Device* gpu,const Track& track,const std::filesystem::path& resources,
             unsigned logEntries=0,unsigned samples=4,Light light=Light::day);
    ~Renderer();
    Renderer(const Renderer&)=delete;
    Renderer& operator=(const Renderer&)=delete;
    void draw(const Request& request,CA::MetalDrawable* drawable=nullptr);
    void drain();
    // Synchronous readback for diagnostics, never used by the driving loop.
    Irradiance readIrradiance();
    void saveFrame(const std::filesystem::path& output);
    void copyFrame(std::span<std::byte> bgra,std::size_t stride);
    const Metrics& metrics() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
