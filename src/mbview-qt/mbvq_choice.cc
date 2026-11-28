/*--------------------------------------------------------------------
 *    The MB-system:  mbvq_choice.cc  11/28/2026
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
 * The choice of the backend from the command line (mbvq.h): the option
 * --renderer, taken out of argv before a program parses its options, comes
 * before MB_RENDERER, and the programs a program starts get its value. No
 * QRhi header: the choice is the same in every build.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "mbvq.h"
#include "mbvq_backend.h"

namespace mbvq {

namespace {

/* the values of --renderer, those of MB_RENDERER, for the line about a bad one */
const char renderer_values[] = "auto, metal, d3d11, d3d12, vulkan, opengl, legacy-gl and null";

/* --renderer's value as choose_backend() took it, for the programs this one
   starts; empty where the option was not given */
std::string tools_renderer;

bool valid_renderer(const char *value) {
  Backend backend = Backend::Null;
  RhiApi api = RhiApi::Default;
  return parse_renderer(value, &backend, &api);
}

}  // namespace

RendererOption take_renderer_option(int *argc, char **argv) {
  RendererOption option;
  if (argc == nullptr || argv == nullptr || *argc < 1)
    return option;
  static const char name[] = "--renderer";
  static const char prefix[] = "--renderer=";
  /* the line about the first bad element; the program's parser rejects it */
  std::string line;
  int kept = 1;
  bool look = true; /* nothing after "--" is looked at */
  for (int i = 1; i < *argc; i++) {
    char *element = argv[i];
    if (look && std::strcmp(element, "--") == 0) {
      look = false;
    }
    else if (look && std::strcmp(element, name) == 0) {
      /* the two-element form takes the next element only where it is a
         valid value; otherwise that element is looked at by itself */
      if (i + 1 < *argc && valid_renderer(argv[i + 1])) {
        option.given = true;
        option.value = argv[++i];
        continue;
      }
      if (line.empty())
        line = std::string("mbview-qt: --renderer needs one of ") + renderer_values;
    }
    else if (look && std::strncmp(element, prefix, sizeof(prefix) - 1) == 0) {
      const char *value = element + sizeof(prefix) - 1;
      if (valid_renderer(value)) {
        option.given = true;
        option.value = value;
        continue;
      }
      if (line.empty())
        line = value[0] == '\0' ? std::string("mbview-qt: --renderer needs one of ") + renderer_values
                                : std::string("mbview-qt: --renderer=") + value + " is not one of " + renderer_values;
    }
    argv[kept++] = element;
  }
  /* argv[argc] is nullptr again, and so are the slots the taken elements
     leave */
  for (int i = kept; i <= *argc; i++)
    argv[i] = nullptr;
  *argc = kept;
  if (!line.empty())
    std::fprintf(stderr, "%s\n", line.c_str());
  /* the copy, taken after the valid elements are gone: the two-element form
     leaves no value behind in it */
  option.arguments.assign(argv, argv + kept);
  return option;
}

void choose_backend(const RendererOption &option) {
  /* the option's value where it was given, and then MB_RENDERER is not read;
     choose_renderer() sets the backend and the API in every case */
  Backend chosen = Backend::Null;
  RhiApi api = RhiApi::Default;
  std::string message;
  if (option.given)
    choose_renderer(option.value.c_str(), &chosen, &api, &message, "--renderer");
  else
    choose_renderer(std::getenv("MB_RENDERER"), &chosen, &api, &message);
  if (!message.empty())
    std::fprintf(stderr, "%s\n", message.c_str());
  tools_renderer = option.given ? option.value : std::string();
  set_backend(chosen, api);
}

std::string renderer_for_tools() { return tools_renderer; }

}  // namespace mbvq
