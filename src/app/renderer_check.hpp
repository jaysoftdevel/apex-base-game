#pragma once

#include <frontier/platform.hpp>
#include <frontier/renderer.hpp>

#include <iosfwd>

namespace relay::app {

const char* graphicsApiName(const rf::GraphicsDriver& driver);
void reportGraphicsSelection(std::ostream&,const rf::Platform&,const rf::GraphicsDriver&);
void reportGraphicsCapabilities(const rf::gfx::Capabilities&);
void reportGraphicsDriver(const rf::Platform&,const rf::gfx::Renderer&);
void reportGraphicsAdapters(const rf::Platform*);
void verifyRenderer(rf::Platform&);

} // namespace relay::app
