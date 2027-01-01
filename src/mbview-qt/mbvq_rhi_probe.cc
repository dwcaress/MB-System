/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_rhi_probe.cc  11/29/2026
 *
 *    Copyright (c) 2026 by
 *    Christian dos Santos Ferreira
 *      MARUM
 *      University of Bremen
 *      Bremen Germany
 *    David W. Caress (caress@mbari.org)
 *      Monterey Bay Aquarium Research Institute
 *      Moss Landing, California, USA
 *    Dale N. Chayes
 *      Center for Coastal and Ocean Mapping
 *      University of New Hampshire
 *      Durham, New Hampshire, USA
 *
 *    MB-System was created by Caress and Chayes in 1992 at the
 *      Lamont-Doherty Earth Observatory
 *      Columbia University
 *      Palisades, NY 10964
 *
 *    See README.md file for copying and redistribution conditions.
 *--------------------------------------------------------------------*/
/*
 * The probes of the start-up check (mbvq_choice.h): whether the platform
 * composes its windows with QRhi, and whether a QRhi of an API can be made
 * here as Qt's window code makes it for a QRhiWidget (for Vulkan without the
 * window, so whether its queue can present there is not asked), with Qt's
 * flags, and can draw the program's views (OpenGL needs the feature the
 * program asks for: instancing by default, which every view of mbview-qt
 * needs, or 32 bit indices). Each probe makes no pipeline and no frame and
 * runs on the GUI thread. It deletes its QRhi before it returns, except for
 * one that works with Direct3D 11, which stays open until the first view has
 * its own (release_check_device(), mbvq.h). Qt's own warnings are neither
 * captured nor silenced. The platform is asked RhiBasedRendering only: on
 * macOS asking it for OpenGL makes an OpenGL context.
 */

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QOffscreenSurface>
#include <QSurfaceFormat>
#include <string>

#include <private/qguiapplication_p.h>
#include <qpa/qplatformintegration.h>
#include <rhi/qrhi.h>
#include <rhi/qrhi_platform.h>

/* Vulkan where Qt has it, its headers were found at build time and Qt's
   default instance has its private header; never on Apple. Elsewhere the
   chain skips Vulkan, which stays an API --renderer can name. */
#if QT_CONFIG(vulkan) && !defined(__APPLE__) && __has_include(<vulkan/vulkan.h>) && \
    __has_include(<private/qvulkandefaultinstance_p.h>)
#define MBVQ_PROBE_VULKAN 1
#include <QVulkanInstance>
#include <private/qvulkandefaultinstance_p.h>
#else
#define MBVQ_PROBE_VULKAN 0
#endif

/* RhiBasedRendering has the value of Qt's library only while the headers
   declare RasterGLSurface: mbrenderer, which compiles this file, must not
   raise Qt's deprecation cut-off to 6.11 or later */
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0) && QT_VERSION < QT_VERSION_CHECK(7, 0, 0)
#if !QT_REMOVAL_QT7_DEPRECATED_SINCE(6, 11)
#error "the deprecation cut-off removes QPlatformIntegration::RasterGLSurface"
#endif
#endif

#include "mbvq_backend.h"
#include "mbvq_choice.h"

namespace mbvq {

namespace rhi_backend {

namespace {

/* the flags of Qt's window code, computed once: PreferSoftwareRenderer where
   QSG_RHI_PREFER_SOFTWARE_RENDERER is not 0, the debug markers and the
   timestamps where QSG_RHI_PROFILE is not 0; and for the probes no smoke test
   warnings */
QRhi::Flags window_flags() {
  static const QRhi::Flags flags = [] {
    QRhi::Flags computed = QRhi::SuppressSmokeTestWarnings;
    if (qEnvironmentVariableIntValue("QSG_RHI_PREFER_SOFTWARE_RENDERER") != 0)
      computed |= QRhi::PreferSoftwareRenderer;
    if (qEnvironmentVariableIntValue("QSG_RHI_PROFILE") != 0)
      computed |= QRhi::EnableDebugMarkers | QRhi::EnableTimestamps;
    return computed;
  }();
  return flags;
}

/* The QRhi of the last probe that worked with Direct3D 11, left open until a
   view has its own (release_check_device()). Until the first picture Windows
   opens the card twice more: for the first window, where Qt asks Direct3D 9
   for the card's name, and for the view. That took 130 to 150 ms each where
   it was measured, and 10 to 20 ms while the program had the card open. Never
   a QRhi with Direct3D 12: those of a card share one device, and a lost one
   would be handed out again as long as it is held. */
QRhi *kept_rhi = nullptr;

/* the device of a QRhi made, and whether it is a software renderer */
void note_device(QRhi *rhi, bool cpu, ProbeResult *result) {
  const QRhiDriverInfo info = rhi->driverInfo();
  result->device = info.deviceName.toStdString();
  if (cpu)
    result->cpu_device = info.deviceType == QRhiDriverInfo::CpuDevice;
}

void probe_metal(ProbeResult *result) {
#if QT_CONFIG(metal)
  /* Qt's own first step, which writes nothing where it fails */
  QRhiMetalInitParams params;
  result->made = result->works = QRhi::probe(QRhi::Metal, &params);
#endif
  if (!result->works)
    result->reason = "no Metal device";
}

void probe_direct3d(RhiApi api, bool software, ProbeResult *result) {
#ifdef _WIN32
  /* a probe made again opens the card anew */
  release_check_device();
  QRhi *rhi = nullptr;
  if (api == RhiApi::Direct3D12) {
    QRhiD3D12InitParams params;
    rhi = QRhi::create(QRhi::D3D12, &params, window_flags());
  }
  else {
    QRhiD3D11InitParams params;
    rhi = QRhi::create(QRhi::D3D11, &params,
                       software ? window_flags() | QRhi::PreferSoftwareRenderer : window_flags());
  }
  if (rhi != nullptr) {
    result->made = result->works = true;
    note_device(rhi, true, result);
    if (api == RhiApi::Direct3D11) {
      kept_rhi = rhi;
      /* where no view is made */
      qAddPostRoutine(release_check_device);
    }
    else {
      delete rhi;
    }
  }
#else
  (void)software;
#endif
  if (!result->works)
    result->reason = api == RhiApi::Direct3D12 ? "no Direct3D 12 device"
                     : software                ? "no Direct3D 11 software device"
                                               : "no Direct3D 11 device";
}

void probe_opengl(ProbeFeature feature, ProbeResult *result) {
#if QT_CONFIG(opengl)
  /* the fallback surface is no context check: a null QRhi is the failure */
  QRhiGles2InitParams params;
  params.format = QSurfaceFormat::defaultFormat();
  QOffscreenSurface *surface = QRhiGles2InitParams::newFallbackSurface(params.format);
  params.fallbackSurface = surface;
  QRhi *rhi = QRhi::create(QRhi::OpenGLES2, &params, window_flags());
  if (rhi != nullptr) {
    result->made = true;
    /* OpenGL reports no device type */
    note_device(rhi, false, result);
    /* the program's views refuse a QRhi without the feature they need (every
       view of mbview-qt one without instancing) */
    if (feature == ProbeFeature::ElementIndexUint) {
      result->works = rhi->isFeatureSupported(QRhi::ElementIndexUint);
      if (!result->works)
        result->reason =
            result->device + " has no 32 bit indices, which need OpenGL, OpenGL ES 3.0 or OES_element_index_uint";
    }
    else {
      result->works = rhi->isFeatureSupported(QRhi::Instancing);
      if (!result->works)
        result->reason = result->device + " has no instancing, which needs OpenGL 3.3 or OpenGL ES 3.0";
    }
    /* the QRhi before its surface */
    delete rhi;
  }
  else {
    result->reason = "no OpenGL context";
  }
  delete surface;
#else
  (void)feature;
  result->reason = "no OpenGL context";
#endif
}

void probe_vulkan(ProbeResult *result) {
#if MBVQ_PROBE_VULKAN
  /* the instance Qt gives a window; never a null one, which some Qt 6.8
     releases dereference. It stays, as for any Vulkan window. */
  QVulkanInstance *instance = QVulkanDefaultInstance::instance();
  if (instance == nullptr) {
    result->reason = "no Vulkan instance";
    return;
  }
  QRhiVulkanInitParams params;
  params.inst = instance;
  QRhi *rhi = QRhi::create(QRhi::Vulkan, &params, window_flags());
  if (rhi != nullptr) {
    result->made = result->works = true;
    note_device(rhi, true, result);
    delete rhi;
  }
  else {
    result->reason = "no Vulkan device";
  }
#else
  /* not compiled: the chain never asks for it (probe_built) */
  result->reason = "no Vulkan instance";
#endif
}

}  // namespace

bool platform_draws() {
  QPlatformIntegration *integration = QGuiApplicationPrivate::platformIntegration();
  return integration != nullptr && integration->hasCapability(QPlatformIntegration::RhiBasedRendering);
}

bool probe_built(RhiApi api) {
  switch (api) {
  case RhiApi::Metal:
#if QT_CONFIG(metal)
    return true;
#else
    return false;
#endif
  case RhiApi::Direct3D11:
  case RhiApi::Direct3D12:
#ifdef _WIN32
    return true;
#else
    return false;
#endif
  case RhiApi::OpenGL:
#if QT_CONFIG(opengl)
    return true;
#else
    return false;
#endif
  case RhiApi::Vulkan:
    return MBVQ_PROBE_VULKAN != 0;
  case RhiApi::Default:
    break;
  }
  return false;
}

bool prefer_software() { return window_flags().testFlag(QRhi::PreferSoftwareRenderer); }

ProbeResult probe_api(RhiApi api, bool software, ProbeFeature feature) {
  ProbeResult result;
  result.api = api;
  result.software = software && api == RhiApi::Direct3D11;
  /* the whole probe: the fallback surface or the instance, the QRhi and its
     deletion */
  QElapsedTimer timer;
  timer.start();
  switch (api) {
  case RhiApi::Metal:
    probe_metal(&result);
    break;
  case RhiApi::Direct3D11:
  case RhiApi::Direct3D12:
    probe_direct3d(api, result.software, &result);
    break;
  case RhiApi::OpenGL:
    probe_opengl(feature, &result);
    break;
  case RhiApi::Vulkan:
    probe_vulkan(&result);
    break;
  case RhiApi::Default:
    result.reason = "no API";
    break;
  }
  result.ms = double(timer.nsecsElapsed()) / 1.0e6;
  return result;
}

ProbeResult probe_api(RhiApi api, bool software) { return probe_api(api, software, ProbeFeature::Instancing); }

bool device_kept() { return kept_rhi != nullptr; }

}  // namespace rhi_backend

void release_check_device() {
  delete rhi_backend::kept_rhi;
  rhi_backend::kept_rhi = nullptr;
}

}  // namespace mbvq
