#ifndef LATIDDO_END_MARK_H
#define LATIDDO_END_MARK_H

#include <string>

// End-of-conversation marks the model sometimes writes in its answer ("END", "[END]",
// "<|im_end|>", "**FIN**", "vale, hasta luegoEND"...): never on screen, and an answer that ends
// with one is a farewell (LatiddoDisplay closes the conversation after it, as with "adiós").
// Plain C++ (tests/text_test.cc).
//
// Dropped: a word that, without the punctuation around it, is "END" or "END_..." in capitals; one
// of END, FIN, EOT, ENDOFTEXT, IM_END, STOP, EXIT (any case) inside brackets ([ ] < > { } | *);
// and the same glued to the end of a word: "luegoEND", "luego.END", "luego[END]",
// "luego<|im_end|>". A capital word ending in END ("WEEKEND", "LEGEND") is kept.
namespace latiddo_end_mark {

// The text without the marks (spaces tidied). *ended: the last word of the text was a mark.
std::string Strip(const std::string& in, bool* ended = nullptr);

}  // namespace latiddo_end_mark

#endif  // LATIDDO_END_MARK_H
