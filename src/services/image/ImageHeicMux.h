#pragma once

// Internal ISOBMFF HEIC container muxer shared by ImageHeic.cpp.

#include <QByteArray>
#include <QList>

namespace FFChan {
namespace image_export_detail {

struct HeicMuxInput {
  int origW = 0;
  int origH = 0;
  int codedW = 0;
  int codedH = 0;
  int bitDepth = 8;
  bool hasAlpha = false;
  QByteArray colorHvcC;
  QByteArray colorSample;
  QByteArray alphaHvcC;
  QByteArray alphaSample;
  int tileW = 0;
  int tileH = 0;
  int gridCols = 0;
  int gridRows = 0;
  QList<QByteArray> colorSamples;
  QList<QByteArray> alphaSamples;
  QByteArray exifTiff;
  QByteArray iccProfile;
  QByteArray xmpPacket;
};

// Extract the `hvcC` box (including its 8-byte header) and all encoded sample
// payloads from a single-track MP4 encoded with `-c:v libx265 -tag:v hvc1`.
bool extractMp4HevcSamples(const QByteArray &mp4, QByteArray &outHvcCBox, QList<QByteArray> &outSamples);

// Convenience single-sample wrapper.
bool extractMp4HevcData(const QByteArray &mp4, QByteArray &outHvcCBox, QByteArray &outSample);

// Assemble an ISO/IEC 23008-12 HEIC still-image container from encoded HEVC
// color (and optional auxiliary alpha) sample(s), grid tiles, and metadata.
QByteArray buildHeicBytes(const HeicMuxInput &in);

} // namespace image_export_detail
} // namespace FFChan
