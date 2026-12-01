/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <QApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <limits>
#include "mobile_core/pen_pressure.h"
#include "mobile_core/brush_feedback.h"
static void require(bool ok,const char *message) {if(!ok)qFatal("%s",message);}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    QTemporaryDir files;require(files.isValid(),"test temporary directory");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,files.path());
    app.setOrganizationName("BrushFeedbackTest");app.setApplicationName("Studio");
    using namespace MobilePenPressure;
    require(maximum()==70,"default pen maximum must be gentle");
    setMaximum(50);
    require(qAbs(pressure(.25)-.5)<.0001 && pressure(.5)==1 && pressure(.9)==1,"lighter force must reach full response");
    require(pressure(0)==0 && pressure(-1)==0 && pressure(std::numeric_limits<qreal>::quiet_NaN())==0,"release and invalid pressure must not paint");
    setMaximum(100);require(qAbs(pressure(.32)-.32)<.0001,"100 percent restores raw pressure");
    app.setProperty("_mobilePenPressureMaximum",QVariant());
    require(maximum()==100,"saved maximum not restored");
    setMaximum(1);require(maximum()==10 && pressure(.1)==1,"pressure maximum lower bound");
    setMaximum(999);require(maximum()==100,"pressure maximum upper bound");
    for(const QColor background:{QColor(Qt::white),QColor(Qt::black),QColor(Qt::gray)}) {
        QImage image(100,100,QImage::Format_ARGB32_Premultiplied);image.fill(background);
        QPainter painter(&image);painter.setPen(Qt::green);
        const QPen old=painter.pen();
        QPolygonF outline;outline<<QPointF(20,30)<<QPointF(80,30);
        MobileBrushFeedback::faintOutline(painter,outline);
        require(painter.pen()==old,"eraser outline leaked painter state");painter.end();
        const QColor line=image.pixelColor(50,30);
        require(line!=background && qAbs(line.red()-background.red())<90,"eraser outline should be visible but faint");
        require(image.pixelColor(50,50)==background,"outline filled the brush interior");
    }
    QWidget canvas;canvas.resize(400,400);canvas.setStyleSheet("background:black;");canvas.show();
    MobileBrushFeedback::SizePreview preview(&canvas);
    QTransform transform;transform.translate(900,-300);transform.rotate(39);transform.scale(2,2);
    preview.preview(20,transform);QTest::qWait(30);
    require(preview.isVisible() && preview.testAttribute(Qt::WA_TransparentForMouseEvents) && preview.focusPolicy()==Qt::NoFocus,"size preview must not intercept painting");
    const QImage image=canvas.grab().toImage();const int center=canvas.rect().center().x();
    require(image.pixelColor(center+20,center).red()>30 && image.pixelColor(center-20,center).red()>30,"size preview must use zoom and remain centered after rotation/pan");
    require(image.pixelColor(center+10,center)==QColor(Qt::black),"preview should not fill canvas");
    QTest::qWait(750);require(!preview.isVisible(),"size preview did not automatically disappear");
    preview.previewOpacity(.35);QTest::qWait(25);
    require(preview.isVisible(),"opacity preview missing");
    const auto opacityImage=canvas.grab().toImage();
    require(opacityImage.pixelColor(center-55,center+13)!=opacityImage.pixelColor(center+55,center+13),"center opacity track does not show response");
    QTest::qWait(750);require(!preview.isVisible(),"opacity feedback did not fade");
    qInfo("PASS: global pen maximum, persistent settings, faint eraser outline and centered zoom-correct non-interactive size feedback");
}