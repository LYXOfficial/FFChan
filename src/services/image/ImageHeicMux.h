// Internal ISOBMFF HEIC container muxer shared by ImageHeic.cpp.
#pragma once

#include <QByteArray>

namespace FFChan {
namespace image_export_detail {

struct HeicMuxInput {
  int origW = 0;
  int origH = 0;
  int codedW = 0;
  int codedH = 0;
  int bitDepth = 8;
  QByteArray colorHvcC;
  QByteArray colorSample;
  bool hasAlpha = false;
  QByteArray alphaHvcC;
  QByteArray alphaSample;
  QByteArray exifTiff;
  QByteArray iccProfile;
  QByteArray xmpPacket;
};

// Extract the single-frame `hvcC` box and HVCC sample payload from an MP4 file.
bool extractMp4HevcData(const QByteArray &mp4, QByteArray &outHvcCBox, QByteArray &outSample);

// Assemble an ISO/IEC 23008-12 HEIC still-image container from encoded HEVC
// color/alpha streams and optional EXIF, ICC, and XMP metadata.
QByteArray buildHeicBytes(const HeicMuxInput &in);

} // namespace image_export_detail
} // namespace FFChan
