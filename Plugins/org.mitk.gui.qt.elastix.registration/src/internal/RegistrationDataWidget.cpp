/*===================================================================

MSI applications for interactive analysis in MITK (M2aia)

Copyright (c) Jonas Cordes.

All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt or https://www.github.com/jtfcordes/m2aia for details.

===================================================================*/

#include "RegistrationDataWidget.h"

#include <QApplication>
#include <QFileDialog>
#include <QMessageBox>
#include <QtConcurrent>

#include <ctime>
#include <iomanip>
#include <sstream>

#include <m2ElxRegistrationHelper.h>
#include <mitkDataStorage.h>
#include <mitkImage.h>
#include <mitkLabelSetImage.h>
#include <mitkNodePredicateAnd.h>
#include <mitkNodePredicateDataType.h>
#include <mitkNodePredicateNot.h>
#include <mitkNodePredicateOr.h>
#include <mitkNodePredicateProperty.h>
#include <mitkPointSet.h>
#include <mitkProgressBar.h>

#ifdef ELASTIX_REGISTRATION_WITH_M2AIA
#include <itksys/SystemTools.hxx>
#include <m2IntervalVector.h>
#include <m2SpectrumImage.h>
#include <m2Tolerance.h>
#include <mitkNodePredicateFunction.h>
#endif

#ifdef ELASTIX_REGISTRATION_WITH_M2AIA
namespace
{
  /// File name of the spectrum image without its extension; the node name if no path is known.
  std::string SourceFileStem(const mitk::DataNode *node)
  {
    for (const auto key : {"m2aia.IO.path", "path"})
    {
      if (auto property = node->GetData()->GetProperty(key))
      {
        const auto path = property->GetValueAsString();
        if (!path.empty())
          return itksys::SystemTools::GetFilenameWithoutLastExtension(path);
      }
    }
    return node->GetName();
  }

  /// <stem>_<centroid>_<tolerance>, e.g. "sample_885.5498_10ppm".
  std::string CentroidImageName(const std::string &stem, double centroid, const m2::Tolerance &tolerance)
  {
    std::ostringstream ss;
    ss << stem << "_" << std::fixed << std::setprecision(4) << centroid << "_";
    ss.unsetf(std::ios_base::floatfield);
    ss << std::setprecision(6) << tolerance.GetValue() << m2::ToString(tolerance.GetUnit());
    return ss.str();
  }
} // namespace
#endif

RegistrationDataWidget::RegistrationDataWidget(QWidget *parent, mitk::DataStorage::Pointer storage)
  : QWidget(parent), m_Parent(parent), m_DataStorage(storage)
{
  m_Controls.setupUi(this);
  m_Controls.imageSelection->SetDataStorage(m_DataStorage);

  
  
  m_RegistrationData = std::make_shared<RegistrationData>();

  // configure image selection
  m_Controls.imageSelection->SetNodePredicate(
    mitk::NodePredicateAnd::New(mitk::NodePredicateOr::New(mitk::TNodePredicateDataType<mitk::Image>::New(),
                                                            mitk::TNodePredicateDataType<mitk::MultiLabelSegmentation>::New()),
                                mitk::NodePredicateNot::New(mitk::NodePredicateProperty::New("helper object"))));
  m_Controls.imageSelection->SetSelectionIsOptional(true);
  m_Controls.imageSelection->SetEmptyInfo(QString("Select image"));
  m_Controls.imageSelection->SetPopUpTitel(QString("Select image node"));

  // configure image mask selection
  m_Controls.imageMaskSelection->SetDataStorage(m_DataStorage);
  m_Controls.imageMaskSelection->SetNodePredicate(
    mitk::NodePredicateAnd::New(mitk::TNodePredicateDataType<mitk::Image>::New(),
                                mitk::NodePredicateNot::New(mitk::NodePredicateProperty::New("helper object"))));
  m_Controls.imageMaskSelection->SetSelectionIsOptional(true);
  m_Controls.imageMaskSelection->SetEmptyInfo(QString("Select image mask"));
  m_Controls.imageMaskSelection->SetPopUpTitel(QString("Select image mask node"));

  // configure image mask selection
  m_Controls.pointSetSelection->SetDataStorage(m_DataStorage);
  m_Controls.pointSetSelection->SetNodePredicate(
    mitk::NodePredicateAnd::New(mitk::TNodePredicateDataType<mitk::PointSet>::New(),
                                mitk::NodePredicateNot::New(mitk::NodePredicateProperty::New("helper object"))));
  m_Controls.pointSetSelection->SetSelectionIsOptional(true);
  m_Controls.pointSetSelection->SetEmptyInfo(QString("Select point set"));
  m_Controls.pointSetSelection->SetPopUpTitel(QString("Select point set node"));

  connect(m_Controls.btnLoadPreset, SIGNAL(clicked()), this, SLOT(OnLoadTransformations()));
  connect(m_Controls.btnSaveTransforms, SIGNAL(clicked()), this, SLOT(OnSaveTransformations()));
  connect(m_Controls.btnApplyTransforms, SIGNAL(clicked()), this, SLOT(OnApplyTransformations()));
  connect(m_Controls.btnRemove, SIGNAL(clicked()), this, SIGNAL(RemoveSelf()));
  connect(m_Controls.addMovingPointSet, SIGNAL(clicked()), this, SLOT(OnAddPointSet()));

  // configure centroid list selection (batch warping of ion images); enabled only for spectrum images
#ifdef ELASTIX_REGISTRATION_WITH_M2AIA
  m_Controls.centroidSelection->SetDataStorage(m_DataStorage);
  m_Controls.centroidSelection->SetNodePredicate(mitk::NodePredicateFunction::New(
    [](const mitk::DataNode *node)
    {
      const auto intervals = dynamic_cast<const m2::IntervalVector *>(node->GetData());
      return intervals != nullptr &&
             (static_cast<unsigned int>(intervals->GetType()) & static_cast<unsigned int>(m2::SpectrumFormat::Centroid));
    }));
  m_Controls.centroidSelection->SetSelectionIsOptional(true);
  m_Controls.centroidSelection->SetEmptyInfo(QString("Select centroid list (batch warping)"));
  m_Controls.centroidSelection->SetPopUpTitel(QString("Select centroid list node"));
  connect(m_Controls.imageSelection,
          &QmitkSingleNodeSelectionWidget::CurrentSelectionChanged,
          this,
          &RegistrationDataWidget::OnImageSelectionChanged);
#else
  m_CentroidSelectionAvailable = false;
#endif
  OnImageSelectionChanged();
}

RegistrationDataWidget::~RegistrationDataWidget() {}

void RegistrationDataWidget::SetDataStorage(mitk::DataStorage::Pointer storage){
  m_DataStorage = storage;
}


void RegistrationDataWidget::OnLoadTransformations()
{
  const QString filter = tr("Elastix Parameterfile (*.txt)");
  const auto paths = QFileDialog::getOpenFileNames(m_Parent, "Load elastix transform parameter files.", "", filter);
  m_RegistrationData->m_Transformations.clear();
  unsigned int i = 0;
  const auto node = m_Controls.imageSelection->GetSelectedNode();
  for (auto p : paths)
  {
    std::ifstream reader(p.toStdString());
    std::string s((std::istreambuf_iterator<char>(reader)), std::istreambuf_iterator<char>());
    m_RegistrationData->m_Transformations.push_back(s);
    node->SetStringProperty((std::string("m2aia.registration.path.") + std::to_string(i)).c_str(), p.toStdString().c_str());
    ++i;
  }
}

void RegistrationDataWidget::OnSaveTransformations()
{
  const QString filter = tr("Elastix Parameterfile (*.txt)");
  QString path;
  unsigned int i = 0;
  const auto node = m_Controls.imageSelection->GetSelectedNode();
  for (auto t : m_RegistrationData->m_Transformations)
  {
    const auto name = m_RegistrationData->m_Name + "_transform" + std::to_string(i) + ".txt";
    auto spath = path.split('/');
    spath.pop_back();
    spath.push_back(name.c_str());
    path = spath.join('/');
    path = QFileDialog::getSaveFileName(
      m_Parent, tr("Save transformation ") + std::to_string(i).c_str() + " file", path, filter);
    std::ofstream(path.toStdString()) << t;

    node->SetStringProperty((std::string("m2aia.registration.path.") + std::to_string(i)).c_str(), path.toStdString().c_str());
    ++i;
  }
}

void RegistrationDataWidget::OnApplyTransformations()
{
  UpdateRegistrationDataFromUI();
  const auto node = m_Controls.imageSelection->GetSelectedNode();
  if (node.IsNull())
  {
    QMessageBox::information(m_Parent, "Missing image selection!", "Please select an image to warp.");
    return;
  }
  if (m_RegistrationData->m_Transformations.empty())
  {
    QMessageBox::information(
      m_Parent, "No transformations!", "Run a registration or load elastix transformation files first.");
    return;
  }

  if (IsSpectrumImageSelected() && GetCentroidNode().IsNotNull())
  {
    ApplyTransformationsToCentroids();
    return;
  }

  // build timestamp suffix
  std::time_t t = std::time(nullptr);
  std::tm tm = *std::localtime(&t);
  std::ostringstream tss;
  tss << std::put_time(&tm, "%Y%m%d_%H%M%S");
  const std::string timestamp = tss.str();

  m2::ElxRegistrationHelper warpingHelper;
  warpingHelper.SetTransformations(m_RegistrationData->m_Transformations);
  mitk::Image::Pointer result;

  if(auto image = dynamic_cast<const mitk::Image *>(node->GetData())){
    result = warpingHelper.WarpImage(image);

    auto newNode = mitk::DataNode::New();
    newNode->SetData(result);
    newNode->SetName(node->GetName() + "_warped_" + timestamp);
    m_DataStorage->Add(newNode, node);
  }
  else if(auto mlSeg = dynamic_cast<const mitk::MultiLabelSegmentation *>(node->GetData())){
    result = warpingHelper.WarpImage(mlSeg->GetGroupImage(0), "short");

    auto newMlSeg = mitk::MultiLabelSegmentation::New();
    newMlSeg->InitializeByLabeledImage(result);

    auto newNode = mitk::DataNode::New();
    newNode->SetData(newMlSeg);
    newNode->SetName(node->GetName() + "_warped_" + timestamp);
    m_DataStorage->Add(newNode, node);
  }
}

void RegistrationDataWidget::ApplyTransformationsToCentroids()
{
#ifdef ELASTIX_REGISTRATION_WITH_M2AIA
  if (m_BatchWarpJob && m_BatchWarpJob->isRunning())
  {
    QMessageBox::information(m_Parent, "Batch warping running", "Wait until the current batch warping has finished.");
    return;
  }

  const auto imageNode = GetImageNode();
  const auto centroidNode = GetCentroidNode();
  const m2::SpectrumImage::Pointer image = dynamic_cast<m2::SpectrumImage *>(imageNode->GetData());
  const auto centroids = dynamic_cast<const m2::IntervalVector *>(centroidNode->GetData());
  if (image.IsNull() || centroids == nullptr)
    return;

  // copy everything the worker needs, the UI may change while it runs
  std::vector<double> centers;
  for (const auto &interval : centroids->GetIntervals())
    centers.push_back(interval.x.mean());
  if (centers.empty())
  {
    QMessageBox::information(m_Parent, "Empty centroid list", QString::fromStdString(centroidNode->GetName()) + " contains no centroids.");
    return;
  }

  const auto tolerance = image->GetTolerance();
  const auto stem = SourceFileStem(imageNode);
  const auto transformations = m_RegistrationData->m_Transformations;
  mitk::Image::Pointer mask;
  if (auto segmentation = image->GetMultilabelSegmentation())
    mask = segmentation->GetGroupImage(0);

  MITK_INFO << "Batch warping " << centers.size() << " ion images of " << imageNode->GetName() << " ("
            << m2::ToString(tolerance) << ")";

  mitk::ProgressBar::GetInstance()->AddStepsToDo(centers.size());
  m_Controls.btnApplyTransforms->setEnabled(false);

  m_BatchWarpJob = std::make_shared<QFutureWatcher<BatchWarpResult>>();
  connect(m_BatchWarpJob.get(),
          &QFutureWatcher<BatchWarpResult>::finished,
          this,
          [this, imageNode, watcher = m_BatchWarpJob.get()]()
          {
            const auto result = watcher->result();
            mitk::ProgressBar::GetInstance()->Reset();
            m_Controls.btnApplyTransforms->setEnabled(true);

            for (const auto &[name, warped] : result.images)
            {
              auto newNode = mitk::DataNode::New();
              newNode->SetData(warped);
              newNode->SetName(name);
              newNode->SetVisibility(false);
              m_DataStorage->Add(newNode, imageNode);
            }

            if (!result.error.empty())
              QMessageBox::warning(m_Parent,
                                   "Batch warping failed",
                                   QString("Warped %1 ion images before an error occurred:\n%2")
                                     .arg(result.images.size())
                                     .arg(QString::fromStdString(result.error)));
          });

  m_BatchWarpJob->setFuture(QtConcurrent::run(
    [image, mask, centers, tolerance, stem, transformations]()
    {
      BatchWarpResult result;
      m2::ElxRegistrationHelper warpingHelper;
      warpingHelper.SetTransformations(transformations);
      std::size_t done = 0;
      try
      {
        for (const auto center : centers)
        {
          auto ionImage = mitk::Image::New();
          ionImage->Initialize(image);
          image->GetImage(center, tolerance.HalfWidth(center), mask, ionImage);

          if (auto warped = warpingHelper.WarpImage(ionImage))
            result.images.emplace_back(CentroidImageName(stem, center, tolerance), warped);
          else
            MITK_WARN << "Warping the ion image at " << center << " failed; it is skipped.";

          ++done;
          QMetaObject::invokeMethod(
            qApp, []() { mitk::ProgressBar::GetInstance()->Progress(); }, Qt::QueuedConnection);
        }
      }
      catch (const std::exception &e)
      {
        result.error = e.what();
        MITK_ERROR << "Batch warping stopped after " << done << " of " << centers.size() << " ion images: " << e.what();
      }
      return result;
    }));
#endif
}

void RegistrationDataWidget::OnImageSelectionChanged()
{
  const bool enable = m_CentroidSelectionAvailable && IsSpectrumImageSelected();
  m_Controls.centroidSelection->setVisible(m_CentroidSelectionAvailable);
  m_Controls.centroidSelection->setEnabled(enable);
  if (!enable && GetCentroidNode().IsNotNull())
    m_Controls.centroidSelection->SetCurrentSelection({});
}

bool RegistrationDataWidget::IsSpectrumImageSelected() const
{
#ifdef ELASTIX_REGISTRATION_WITH_M2AIA
  const auto node = GetImageNode();
  return node.IsNotNull() && dynamic_cast<m2::SpectrumImage *>(node->GetData()) != nullptr;
#else
  return false;
#endif
}

void RegistrationDataWidget::OnAddPointSet()
{
  if (HasImage())
  {
    auto imageNode = GetImageNode();
    auto node = mitk::DataNode::New();
    node->SetData(mitk::PointSet::New());
    node->SetName(imageNode->GetName() + " (points)");
    auto s = GetImage()->GetGeometry()->GetSpacing()[0];
    node->SetFloatProperty("point 2D size", s);
    node->SetProperty("color", mitk::ColorProperty::New(0.0f, 1.0f, 1.0f));
    m_DataStorage->Add(node, imageNode);
    m_Controls.pointSetSelection->SetCurrentSelection({node});
  }else{
    QMessageBox::information(m_Parent, "Missing image selection!","Please select an image before proceeding. No image has been selected currently.");
  }

}

void RegistrationDataWidget::UpdateRegistrationDataFromUI()
{
  
  m_RegistrationData->m_Image = GetImage();
  if(HasImage()) m_RegistrationData->m_Name = GetImageNode()->GetName();
  m_RegistrationData->m_Mask = GetMask();
  m_RegistrationData->m_PointSet = GetPointSet();
  
}

std::shared_ptr<RegistrationData> RegistrationDataWidget::GetRegistrationData()
{
  UpdateRegistrationDataFromUI();
  return m_RegistrationData;
}

const RegistrationData* RegistrationDataWidget::GetRegistrationData() const
{
  return m_RegistrationData.get();
}

bool RegistrationDataWidget::HasImage() const
{
  return m_Controls.imageSelection->GetSelectedNode().IsNotNull();
}

bool RegistrationDataWidget::HasMask() const
{
  return m_Controls.imageMaskSelection->GetSelectedNode().IsNotNull();
}

bool RegistrationDataWidget::HasPointSet() const
{
  return m_Controls.pointSetSelection->GetSelectedNode().IsNotNull();
}

mitk::DataNode::Pointer RegistrationDataWidget::GetImageNode() const
{
  return m_Controls.imageSelection->GetSelectedNode();
}

mitk::DataNode::Pointer RegistrationDataWidget::GetMaskNode() const
{
  return m_Controls.imageMaskSelection->GetSelectedNode();
}

mitk::DataNode::Pointer RegistrationDataWidget::GetPointSetNode() const
{
  return m_Controls.pointSetSelection->GetSelectedNode();
}

mitk::DataNode::Pointer RegistrationDataWidget::GetCentroidNode() const
{
  return m_Controls.centroidSelection->GetSelectedNode();
}

int RegistrationDataWidget::GetIndex() const{
  return m_Controls.index->value();
}


mitk::Image::Pointer RegistrationDataWidget::GetImage() const
{
  if(HasImage())
    return dynamic_cast<mitk::Image *>(GetImageNode()->GetData());
  return nullptr;
}

mitk::Image::Pointer RegistrationDataWidget::GetMask() const
{
  if(HasMask())
    return dynamic_cast<mitk::Image *>(GetMaskNode()->GetData());
  return nullptr;
}


mitk::PointSet::Pointer RegistrationDataWidget::GetPointSet() const {
  if(HasPointSet())
    return dynamic_cast<mitk::PointSet *>(GetPointSetNode()->GetData());
  return nullptr;
}

bool RegistrationDataWidget::HasTransformations() const{
  return !GetRegistrationData()->m_Transformations.empty();
}

void RegistrationDataWidget::SetTransformations(const std::vector<std::string> & data){
  GetRegistrationData()->m_Transformations = data;
}

std::vector<std::string> RegistrationDataWidget::GetTransformations() const{
  return GetRegistrationData()->m_Transformations;
}

void RegistrationDataWidget::EnableButtons(bool enable){  
    m_Controls.btnApplyTransforms->setVisible(enable);
    m_Controls.btnLoadPreset->setVisible(enable);
    m_Controls.btnRemove->setVisible(enable);
    m_Controls.btnSaveTransforms->setVisible(enable);
    // the centroid list only drives "Apply transformations", which the fixed entity does not offer
#ifdef ELASTIX_REGISTRATION_WITH_M2AIA
    m_CentroidSelectionAvailable = enable;
#endif
    OnImageSelectionChanged();
}