/**
 * @file kvmeshexport.cpp
 * @brief S24: saves your own prims as a mesh file for the model uploader
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include "llviewerprecompiledheaders.h"

#include "kvmeshexport.h"

#include "kvlang.h"
#include "llagent.h"
#include "llimagepng.h"
#include "llinventoryfunctions.h"
#include "llinventorymodel.h"
#include "lllocalbitmaps.h"
#include "llviewerinventory.h"
#include "llviewertexture.h"
#include "llviewertexturelist.h"
#include "llface.h"
#include "llfilepicker.h"
#include "llnotificationsutil.h"
#include "llprimitive.h"
#include "llselectmgr.h"
#include "lltextureentry.h"
#include "llviewermenufile.h"
#include "llviewerobject.h"
#include "llvolume.h"

#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <sstream>

// +--------------------------------------------------------------------------+
// | S24 prims to mesh                                                        |
// |                                                                          |
// | Each prim is rebuilt at full detail and placed relative to the root.     |
// | Texture repeats, offsets, rotation and planar mapping are written into   |
// | the mesh, so the same textures line up when applied to the upload. Faces |
// | sharing a texture, tint and finish become one material.                  |
// |                                                                          |
// | Textures can be saved beside the file for the uploader: local textures   |
// | are copied, and textures in inventory only when the agent created them.  |
// |                                                                          |
// | The prims' own coarser shapes are written as _LOD2, _LOD1 and _LOD0      |
// | files, which the uploader loads by itself.                               |
// +--------------------------------------------------------------------------+

// TODO S24: restore textures, tint and finish on the uploaded mesh. Only worth doing if it needs no extra steps
//           from the user.

// llface.cpp
void planarProjection(LLVector2& tc, const LLVector4a& normal, const LLVector4a& center, const LLVector4a& vec);

namespace
{
    constexpr F32 FULL_DETAIL = 4.f;

    // the viewer's own prim detail levels, below full
    struct Level { F32 detail; const char* suffix; };
    constexpr Level LOWER[] = { { 2.5f, "_LOD2" }, { 1.5f, "_LOD1" }, { 1.f, "_LOD0" } };

    struct Material
    {
        LLColor4 color;
        LLUUID texture;
        std::ostringstream indices;
        S32 triangles = 0;
    };

    struct Mesh
    {
        std::ostringstream positions, normals, texcoords;
        S32 vertices = 0;
        std::map<std::string, Material> materials;      // by texture and tint
        S32 triangles = 0;

        Mesh()
        {
            for (std::ostringstream* s : { &positions, &normals, &texcoords }) { s->imbue(std::locale::classic()); }
        }
    };

    void tell(const std::string& message)
    {
        LLNotificationsUtil::add("GenericAlert", LLSD().with("MESSAGE", message));
    }

    std::string xmlName(const std::string& name)
    {
        std::string out;
        for (const char c : name)
        {
            out += (isalnum((unsigned char)c) || c == '-') ? c : '_';
        }
        return out.empty() ? std::string("prims") : out.substr(0, 48);
    }

    // the transform the viewer applies when drawing a face (llface.cpp)
    LLVector2 alignTexture(const LLVector2& in, const LLTextureEntry& te)
    {
        F32 offset_s, offset_t, scale_s, scale_t;
        te.getOffset(&offset_s, &offset_t);
        te.getScale(&scale_s, &scale_t);
        const F32 c = cosf(te.getRotation()), s = sinf(te.getRotation());
        const F32 u = in.mV[0] - 0.5f, v = in.mV[1] - 0.5f;
        return LLVector2((u * c + v * s) * scale_s + offset_s + 0.5f, (-u * s + v * c) * scale_t + offset_t + 0.5f);
    }

    void addPrim(Mesh& mesh, LLViewerObject* object, const LLViewerObject* root, F32 detail)
    {
        LLPointer<LLVolume> volume = new LLVolume(object->getVolume()->getParams(), detail);
        const LLVector3 scale = object->getScale();
        const bool is_root = object == root;
        const LLVector3 offset = is_root ? LLVector3::zero : object->getPosition();
        const LLQuaternion turn = is_root ? LLQuaternion::DEFAULT : object->getRotation();
        LLVector4a scale4;
        scale4.load3(scale.mV);

        for (S32 f = 0; f < volume->getNumVolumeFaces() && f < object->getNumTEs(); ++f)
        {
            const LLVolumeFace& face = volume->getVolumeFace(f);
            const LLTextureEntry* te = object->getTE((U8)f);
            if (!te || te->getColor().mV[VALPHA] < 0.01f || !face.mTexCoords) { continue; }    // see-through faces are left out

            const LLColor4& color = te->getColor();
            // the finish does not upload, so faces that differ in it stay apart to be picked and reapplied
            const std::string key = te->getID().asString()
                + llformat(" %.3f %.3f %.3f %.3f", color.mV[0], color.mV[1], color.mV[2], color.mV[3])
                + llformat(" %d %d %d %.2f", te->getShiny(), te->getBumpmap(), te->getFullbright(), te->getGlow());
            Material& material = mesh.materials[key];
            material.color = color;
            material.texture = te->getID();

            const S32 base = mesh.vertices;
            const bool planar = te->getTexGen() == LLTextureEntry::TEX_GEN_PLANAR;
            for (S32 i = 0; i < face.mNumVertices; ++i)
            {
                const LLVector3 local(face.mPositions[i].getF32ptr());
                const LLVector3 local_normal(face.mNormals[i].getF32ptr());

                LLVector3 position = local.scaledVec(scale) * turn + offset;
                LLVector3 normal(local_normal.mV[0] / scale.mV[0], local_normal.mV[1] / scale.mV[1], local_normal.mV[2] / scale.mV[2]);
                normal.normVec();
                normal = normal * turn;

                LLVector2 tc = face.mTexCoords[i];
                if (planar)
                {
                    LLVector4a scaled = face.mPositions[i];
                    scaled.mul(scale4);
                    planarProjection(tc, face.mNormals[i], *face.mCenter, scaled);
                }
                tc = alignTexture(tc, *te);

                mesh.positions << position.mV[0] << ' ' << position.mV[1] << ' ' << position.mV[2] << ' ';
                mesh.normals << normal.mV[0] << ' ' << normal.mV[1] << ' ' << normal.mV[2] << ' ';
                mesh.texcoords << tc.mV[0] << ' ' << tc.mV[1] << ' ';
                ++mesh.vertices;
            }

            for (S32 i = 0; i + 2 < face.mNumIndices; i += 3)
            {
                const U16* corner = face.mIndices + i;
                LLVector4a a, b, cross;
                a.setSub(face.mPositions[corner[1]], face.mPositions[corner[0]]);
                b.setSub(face.mPositions[corner[2]], face.mPositions[corner[0]]);
                cross.setCross3(a, b);
                if (cross.dot3(cross).getF32() <= 1e-14f) { continue; }     // prim ends can fold to nothing

                material.indices << base + corner[0] << ' ' << base + corner[1] << ' ' << base + corner[2] << ' ';
                ++material.triangles;
                ++mesh.triangles;
            }
        }
    }

    std::string source(const std::string& id, const std::string& values, S32 count, const char* params)
    {
        const S32 stride = (S32)strlen(params);
        std::ostringstream out;
        out << "<source id=\"" << id << "\"><float_array id=\"" << id << "-a\" count=\"" << count * stride << "\">" << values
            << "</float_array><technique_common><accessor source=\"#" << id << "-a\" count=\"" << count << "\" stride=\"" << stride << "\">";
        for (S32 i = 0; i < stride; ++i) { out << "<param name=\"" << params[i] << "\" type=\"float\"/>"; }
        out << "</accessor></technique_common></source>\n";
        return out.str();
    }

    typedef std::map<LLUUID, std::string> image_map_t;     // texture to the file saved beside the mesh

    std::string collada(const Mesh& mesh, const std::string& name, const image_map_t& images)
    {
        std::ostringstream library, effects, materials, triangles, bindings;
        std::set<LLUUID> listed;
        effects.imbue(std::locale::classic());
        S32 n = 0;
        for (const auto& entry : mesh.materials)
        {
            const Material& m = entry.second;
            const std::string id = llformat("face%d", n++);
            if (!m.triangles) { continue; }
            // a material has a texture or a colour, not both
            effects << "<effect id=\"" << id << "-fx\"><profile_COMMON><technique sid=\"common\"><lambert><diffuse>";
            const auto image = images.find(m.texture);
            if (image != images.end())
            {
                const std::string image_id = "img-" + m.texture.asString();
                if (listed.insert(m.texture).second)
                {
                    library << "<image id=\"" << image_id << "\"><init_from>" << image->second << "</init_from></image>\n";
                }
                effects << "<texture texture=\"" << image_id << "\" texcoord=\"UV\"/>";
            }
            else
            {
                effects << "<color>" << m.color.mV[0] << ' ' << m.color.mV[1] << ' ' << m.color.mV[2] << ' ' << m.color.mV[3] << "</color>";
            }
            effects << "</diffuse></lambert></technique></profile_COMMON></effect>\n";
            materials << "<material id=\"" << id << "\" name=\"" << id << "\"><instance_effect url=\"#" << id << "-fx\"/></material>\n";
            triangles << "<triangles material=\"" << id << "\" count=\"" << m.triangles << "\">"
                      << "<input semantic=\"VERTEX\" source=\"#v\" offset=\"0\"/><input semantic=\"NORMAL\" source=\"#n\" offset=\"0\"/>"
                      << "<input semantic=\"TEXCOORD\" source=\"#t\" offset=\"0\" set=\"0\"/><p>" << m.indices.str() << "</p></triangles>\n";
            bindings << "<instance_material symbol=\"" << id << "\" target=\"#" << id << "\"/>";
        }

        std::ostringstream out;
        out << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
               "<COLLADA xmlns=\"http://www.collada.org/2005/11/COLLADASchema\" version=\"1.4.1\">\n"
               "<asset><contributor><authoring_tool>S24 Viewer</authoring_tool></contributor>"
               "<unit name=\"meter\" meter=\"1\"/><up_axis>Z_UP</up_axis></asset>\n"
            << "<library_images>\n" << library.str() << "</library_images>\n"
            << "<library_effects>\n" << effects.str() << "</library_effects>\n"
            << "<library_materials>\n" << materials.str() << "</library_materials>\n"
            << "<library_geometries><geometry id=\"g\" name=\"" << name << "\"><mesh>\n"
            << source("p", mesh.positions.str(), mesh.vertices, "XYZ")
            << source("n", mesh.normals.str(), mesh.vertices, "XYZ")
            << source("t", mesh.texcoords.str(), mesh.vertices, "ST")
            << "<vertices id=\"v\"><input semantic=\"POSITION\" source=\"#p\"/></vertices>\n"
            << triangles.str()
            << "</mesh></geometry></library_geometries>\n"
            << "<library_visual_scenes><visual_scene id=\"s\"><node id=\"" << name << "\" name=\"" << name << "\">"
            << "<instance_geometry url=\"#g\"><bind_material><technique_common>" << bindings.str()
            << "</technique_common></bind_material></instance_geometry></node></visual_scene></library_visual_scenes>\n"
            << "<scene><instance_visual_scene url=\"#s\"/></scene>\n</COLLADA>\n";
        return out.str();
    }

    // one save: the mesh, and the textures still to arrive before the file can be written
    struct Job
    {
        Mesh mesh;
        Mesh lower[LL_ARRAY_SIZE(LOWER)];
        std::string name;
        std::string path;                   // of the .dae
        S32 prims = 0;
        std::vector<LLUUID> local, made;    // textures that may be saved
        S32 refused = 0;                    // textures that are not the agent's to save
        S32 failed = 0;
        S32 waiting = 0;
        bool textures = false;
        image_map_t images;
        S32 numbered = 0;                   // image file names handed out
    };
    typedef std::shared_ptr<Job> job_t;

    struct Fetch
    {
        job_t job;
        LLUUID id;
    };

    // in inventory with the agent as creator
    bool madeByAgent(const LLUUID& id)
    {
        LLInventoryModel::cat_array_t categories;
        LLInventoryModel::item_array_t items;
        LLAssetIDMatches matches(id);
        gInventory.collectDescendentsIf(gInventory.getRootFolderID(), categories, items, LLInventoryModel::INCLUDE_TRASH, matches);
        for (const LLPointer<LLViewerInventoryItem>& item : items)
        {
            if (item->getCreatorUUID() == gAgentID && item->getPermissions().getOwner() == gAgentID) { return true; }
        }
        return false;
    }

    // the file name for one texture beside the mesh
    std::string imageName(Job& job, const std::string& extension)
    {
        return job.name + llformat("_tex%d", ++job.numbered) + extension;
    }

    std::filesystem::path wide(const std::string& utf8)
    {
        return std::filesystem::path(ll_convert<std::wstring>(utf8));
    }

    bool writeFile(const std::string& path, const std::string& document)
    {
        llofstream out(path.c_str(), std::ios::binary);
        out << document;
        out.close();
        return !out.fail();
    }

    void write(const job_t& job)
    {
        bool written = writeFile(job->path, collada(job->mesh, job->name, job->images));

        std::string levels[LL_ARRAY_SIZE(LOWER)];    // triangle counts, for the message
        const size_t dot = job->path.rfind('.');
        for (size_t i = 0; written && dot != std::string::npos && i < LL_ARRAY_SIZE(LOWER); ++i)
        {
            const std::string path = job->path.substr(0, dot) + LOWER[i].suffix + job->path.substr(dot);
            written = writeFile(path, collada(job->lower[i], job->name, job->images));
            levels[i] = llformat("%d", job->lower[i].triangles);
        }
        if (!written)
        {
            tell(kvtr("The file could not be written."));
            return;
        }

        std::string message = kvtrf("Saved [PRIMS] prims as [TRIANGLES] triangles. Load the file with Upload Model to check it and see the cost.",
            { { "[PRIMS]", llformat("%d", job->prims) }, { "[TRIANGLES]", llformat("%d", job->mesh.triangles) } });
        if (dot != std::string::npos)
        {
            message += "\n\n" + kvtrf("Lower detail files saved beside it: [MEDIUM], [LOW] and [LOWEST] triangles. The uploader loads them by itself.",
                { { "[MEDIUM]", levels[0] }, { "[LOW]", levels[1] }, { "[LOWEST]", levels[2] } });
        }
        if (job->textures)
        {
            message += "\n\n" + kvtrf("Textures saved with it: [N]. Turn on Textures in the uploader to send them.",
                { { "[N]", llformat("%d", (S32)job->images.size()) } });
        }
        // said even when nothing qualified, so a missing question is never a mystery
        const S32 missing = job->refused + job->failed;
        if (missing && (job->textures || (job->local.empty() && job->made.empty())))
        {
            message += "\n\n" + kvtrf("Textures left out: [N]. Only local textures, and textures you created, can be saved.",
                { { "[N]", llformat("%d", missing) } });
        }
        tell(message);
    }

    void onTexture(bool success, LLViewerFetchedTexture*, LLImageRaw* raw, LLImageRaw*, S32, bool final, void* userdata)
    {
        Fetch* fetch = static_cast<Fetch*>(userdata);
        if (success && !final) { return; }      // a coarser level: wait for the full one

        const job_t job = fetch->job;
        --job->waiting;
        bool saved = false;
        if (success && raw)
        {
            const std::string file = imageName(*job, ".png");
            LLPointer<LLImagePNG> png = new LLImagePNG;
            if (png->encode(raw, 0.f) && png->save(gDirUtilp->add(gDirUtilp->getDirName(job->path), file)))
            {
                job->images[fetch->id] = file;
                saved = true;
            }
        }
        if (!saved) { ++job->failed; }
        delete fetch;
        if (!job->waiting) { write(job); }
    }

    void saveTo(const job_t& job, const std::string& path)
    {
        job->path = path;
        if (!job->textures)
        {
            write(job);
            return;
        }

        const std::string folder = gDirUtilp->getDirName(path);
        for (const LLUUID& id : job->local)
        {
            LLLocalBitmapMgr* locals = LLLocalBitmapMgr::getInstance();
            const std::string from = locals->getFilename(locals->getTrackingID(id));
            std::string extension = gDirUtilp->getExtension(from);
            const std::string file = imageName(*job, "." + extension);
            std::error_code error;
            std::filesystem::copy_file(wide(from), wide(gDirUtilp->add(folder, file)), std::filesystem::copy_options::overwrite_existing, error);
            if (from.empty() || error) { ++job->failed; }
            else { job->images[id] = file; }
        }

        if (job->made.empty())
        {
            write(job);
            return;
        }
        // counted first: a texture already in memory may answer straight away
        const std::vector<LLUUID> made = job->made;
        job->waiting = (S32)made.size();
        for (const LLUUID& id : made)
        {
            LLViewerFetchedTexture* texture = LLViewerTextureManager::getFetchedTexture(id, FTT_DEFAULT, true, DXTextureBase::BOOST_PREVIEW);
            texture->forceToSaveRawImage(0);
            texture->setLoadedCallback(onTexture, 0, true, false, new Fetch{ job, id }, nullptr, false);
        }
    }

    void askWhere(const job_t& job)
    {
        LLFilePickerReplyThread::startPicker(
            [job](const std::vector<std::string>& files, LLFilePicker::ELoadFilter, LLFilePicker::ESaveFilter)
            {
                if (!files.empty()) { saveTo(job, files[0]); }
            },
            LLFilePicker::FFSAVE_COLLADA, job->name + ".dae");
    }
}

void kvmeshexport::saveSelection()
{
    LLObjectSelectionHandle selection = LLSelectMgr::getInstance()->getSelection();
    LLViewerObject* first = selection->getFirstObject();
    if (!first) { return; }
    LLViewerObject* root = first->getRootEdit();

    std::vector<LLViewerObject*> prims;
    for (LLObjectSelection::iterator it = selection->begin(); it != selection->end(); ++it)
    {
        LLSelectNode* node = *it;
        LLViewerObject* object = node->getObject();
        if (!object) { continue; }
        if (!node->mValid)
        {
            tell(kvtr("The object's details are still arriving. Try again in a moment."));
            return;
        }
        if (object->getRootEdit() != root)
        {
            tell(kvtr("Select one object or linkset at a time."));
            return;
        }
        if (object->getPCode() != LL_PCODE_VOLUME || !object->getVolume() || object->isSculpted())
        {
            tell(kvtr("Only ordinary prims can be saved. This selection has a sculpt, mesh or plant in it."));
            return;
        }
        // made and held by you, every prim: this must never become a way to copy other people's work
        if (node->mPermissions->getCreator() != gAgentID || node->mPermissions->getOwner() != gAgentID)
        {
            tell(kvtrf("You can only save objects you created and own. [NAME] is not one of them.", { { "[NAME]", node->mName } }));
            return;
        }
        prims.push_back(object);
    }
    if (prims.empty()) { return; }

    // built now, while the selection is known to be good
    LLSelectNode* root_node = selection->getFirstRootNode(nullptr, true);
    const job_t job = std::make_shared<Job>();
    job->name = xmlName(root_node ? root_node->mName : std::string());
    job->prims = (S32)prims.size();
    for (LLViewerObject* object : prims)
    {
        addPrim(job->mesh, object, root, FULL_DETAIL);
        for (size_t i = 0; i < LL_ARRAY_SIZE(LOWER); ++i) { addPrim(job->lower[i], object, root, LOWER[i].detail); }
    }
    if (!job->mesh.triangles)
    {
        tell(kvtr("There is nothing to save: every face is fully transparent."));
        return;
    }

    std::set<LLUUID> seen = { IMG_DEFAULT, IMG_WHITE, IMG_INVISIBLE, IMG_TRANSPARENT, DEFAULT_OBJECT_TEXTURE, LLUUID::null };  // nothing to send
    for (const auto& entry : job->mesh.materials)
    {
        const LLUUID& id = entry.second.texture;
        if (!entry.second.triangles || !seen.insert(id).second) { continue; }
        if (LLLocalBitmapMgr::getInstance()->isLocal(id)) { job->local.push_back(id); }
        else if (madeByAgent(id)) { job->made.push_back(id); }
        else { ++job->refused; }
    }
    if (job->local.empty() && job->made.empty())
    {
        askWhere(job);
        return;
    }

    const std::string question = kvtrf("Save the textures too? [N] can be saved with the mesh. Uploading them with it creates new copies, and each may cost an upload fee.",
        { { "[N]", llformat("%d", (S32)(job->local.size() + job->made.size())) } });
    LLNotificationsUtil::add("S24SaveMeshTextures", LLSD().with("MESSAGE", question), LLSD(),
        [job](const LLSD& notification, const LLSD& response)
        {
            const S32 choice = LLNotificationsUtil::getSelectedOption(notification, response);
            if (choice == 2) { return; }
            job->textures = choice == 0;
            askWhere(job);
        });
}
