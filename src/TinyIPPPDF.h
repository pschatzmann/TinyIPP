/**
 * @file TinyIPPPDF.h
 * @brief Optional: PDF documents. Needs https://github.com/pschatzmann/TinyPDF
 *
 * To print a PDF which is created by the sketch we just use the client as output
 * of the PDFDocument:
 * @code
 * PDFDocument pdf(printer);  // IPPClient
 *
 * printer.beginJob(IPPFormat::Pdf);
 * pdf.begin();
 * pdf.println("Hello World");
 * if (pdf.end()) printer.endJob(); else printer.abortJob();
 * @endcode
 */
#pragma once

#include <TinyPDF.h>

#include "TinyIPP/IPPPDFStore.h"
#include "TinyIPP/IPPRasterToPDF.h"
