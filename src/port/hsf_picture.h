#ifndef HSF_PICTURE_H
#define HSF_PICTURE_H

#include "genie_model.h"

#include <string>

// The pictures inside a model file (as on the disc, decompressed)
int hsf_picture_count(const std::vector<uint8_t> &file);
std::string hsf_picture_name(const std::vector<uint8_t> &file, int index);
bool hsf_picture_get(const std::vector<uint8_t> &file, int index, GeniePicture &out);
bool hsf_picture_set(std::vector<uint8_t> &file, int index, const GeniePicture &picture); // of any size
int hsf_material_count(const std::vector<uint8_t> &file);
uint8_t *hsf_material_colors(std::vector<uint8_t> &file, int index); // three colors of three bytes

#endif
