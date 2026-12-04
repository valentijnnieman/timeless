#pragma once
#include "timeless/gl.hpp"
#include "assimp/Importer.hpp"
#include "assimp/postprocess.h"
#include "assimp/scene.h"
#include "timeless/components/animation_data.hpp"
#include "timeless/components/component.hpp"
#include "timeless/components/mesh.hpp"
#include "timeless/components/texture.hpp"
#include <memory>
#include <map>
#include <optional>
#include <unordered_map>

struct SkeletonBone {
    std::string name;
    int parentIndex; // -1 if root
    std::vector<int> childrenIndices;
    // The bone's rest (bind) local transform, straight from the node hierarchy.
    // Used as the fallback pose for any clip that doesn't animate this bone, so
    // un-keyframed bones hold their bind offset instead of collapsing to identity.
    glm::mat4 restLocalTransform = glm::mat4(1.0f);
};

class Model : public Component {
public:
  Assimp::Importer import;
  const aiScene *scene;  

  // The scene's clips, converted once and shared by every SkeletalAnimation
  // on this model (see SkeletalAnimation::loadAnimations()). Empty until the
  // first one is made.
  std::shared_ptr<const AnimationSet> animation_set;

  bool hidden = false;

  std::optional<float> metallic;
  std::optional<float> roughness;
  glm::vec3 color_tint = glm::vec3(1.0f);
  float alpha = 1.0f;

  float index = 0.0f;
  // Per-instance shader data (the aModelParams attribute of instanced draws),
  // given no meaning by the engine. Shared by every entity on this Model; an
  // InstanceParams component gives one entity its own.
  glm::vec4 params = glm::vec4(0.1f, 0.1f, 0.0f, 0.0f);

  // Model-space axis-aligned bounds over every mesh vertex, computed once at
  // load. render() draws each mesh with the entity's transform->model applied
  // straight to these same vertex positions (skinned meshes additionally go
  // through bone matrices, which are identity at rest), so transforming this
  // box by transform->model bounds what is actually on screen. Used for mouse
  // picking so a hit box can cover a whole 3D model instead of a flat quad.
  // Only meaningful when has_local_aabb is true.
  glm::vec3 local_aabb_min = glm::vec3(0.0f);
  glm::vec3 local_aabb_max = glm::vec3(0.0f);
  bool has_local_aabb = false;

  // The box above is the bind pose, but an animated model is never drawn in
  // it: clips move and bend bones, so the drawn figure can sit off that box.
  // For picking against the *current* pose, these hold the bind-space bounds
  // of the vertices each bone mainly drives (indexed like the shader's
  // boneMatrices; min > max marks a bone that drives none). Transforming each
  // box by its bone's pose matrix bounds the posed figure. Vertices the shader
  // leaves unskinned (no bones on the mesh, or zero total weight) go in
  // unskinned_aabb_* instead.
  std::vector<glm::vec3> bone_aabb_min;
  std::vector<glm::vec3> bone_aabb_max;
  glm::vec3 unskinned_aabb_min = glm::vec3(0.0f);
  glm::vec3 unskinned_aabb_max = glm::vec3(0.0f);
  bool has_unskinned_aabb = false;

  Model(const std::string &path, std::shared_ptr<Texture> texture,
        std::shared_ptr<Shader> shader)
      : texture(texture), shader(shader) {
    loadModel(path);
  }
  Model(const std::string &path, std::shared_ptr<Shader> shader, bool from_blender = false)
      : shader(shader) {
    loadModel(path, from_blender);
  }
  Model(const std::string &path, std::shared_ptr<Shader> shader, float index, bool from_blender = false)
      : shader(shader), index(index) {
    loadModel(path, from_blender);
  }
  Model(const std::vector<uint8_t> &data, std::shared_ptr<Shader> shader, bool from_blender = false)
      : shader(shader) {
    loadModelFromMemory(data, from_blender);
  }
  Model(const std::vector<uint8_t> &data, std::shared_ptr<Shader> shader, float index, bool from_blender = false)
      : shader(shader), index(index) {
    loadModelFromMemory(data, from_blender);
  }
  ~Model() {
    for (auto &mesh : meshes) {
      glDeleteVertexArrays(1, &mesh->VAO);
      glDeleteBuffers(1, &mesh->VBO);
      glDeleteBuffers(1, &mesh->EBO);
    }
  }
  void render(glm::mat4 global_model_matrix, float delta_time = 0.016f, bool use_skinning = false);
  void instanced_render(GLsizei instance_count);
  std::vector<std::shared_ptr<Mesh>> meshes;

  std::vector<BoneInfo> boneInfos;
  std::unordered_map<std::string, unsigned int> boneMapping; // maps a bone name to its index
  std::vector<SkeletonBone> skeletonBones;
  // Accumulated transform of all non-bone scene nodes above the skeleton root.
  // Used as the initial parent transform when computing animated bone poses.
  glm::mat4 skeletonRootNodeTransform = glm::mat4(1.0f);

  // Maps node name -> index into meshes[], for applying object-level animations
  // directly to mesh nodeTransforms (non-skinned / no-bone objects).
  std::unordered_map<std::string, size_t> meshNodeMap;

  // Optional normal map for webgl_model_cooktor_normal shader.
  // Bound to GL_TEXTURE2 during render().
  std::shared_ptr<Texture> normal_texture;

private:
  std::shared_ptr<Texture> texture;
  std::shared_ptr<Shader> shader;
  std::string directory;

  void collectBones(const aiScene* scene);
  void compute_local_aabb();
  void loadModel(const std::string &path, bool from_blender = false);
  void loadModelFromMemory(const std::vector<uint8_t> &data, bool from_blender = false);
  void processLoadedScene();
  void processNode(aiNode *node, const aiScene *scene, glm::mat4 parentTransform = glm::mat4(1.0f));
  void processBone(aiNode *node, const aiScene *scene, int parentBoneIndex = -1, glm::mat4 parentTransform = glm::mat4(1.0f));
  std::shared_ptr<Mesh> processMesh(aiMesh *mesh, const aiScene *scene, glm::mat4 nodeTransform, glm::vec3 diffuseColor, glm::vec3 specularColor);
};
