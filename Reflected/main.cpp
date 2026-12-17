#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <iostream>
#include <string>
#include <vector>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <direct.h>
#include "Header.h"
#include "Texture.h"
#include "Room.h"
#include "Camera.h"
#include "Portal.h"

const unsigned int WIDTH = 1920;
const unsigned int HEIGHT = 1080;
const int MAX_PORTAL_DEPTH = 6;

float deltaTime = 0.0f;
float lastFrame = 0.0f;

int currentRoom = 0;
int roomsDrawn = 0;
bool doorSwapped = false;

struct ScreenRect {
    float minX, minY, maxX, maxY;
};

void framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
    glViewport(0, 0, width, height);
}

void processInput(GLFWwindow* window, float speed)
{
    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        glfwSetWindowShouldClose(window, true);

    const float cameraSpeed = speed * deltaTime;
    const float cameraSpeedS = speed / 2 * deltaTime;

    glm::vec3 front = camera.front;
    front.y = 0.0f;
    front = glm::normalize(front);

    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
        camera.pos += cameraSpeed * front;
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
        camera.pos -= cameraSpeedS * front;
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
        camera.pos -= glm::normalize(glm::cross(front, camera.up)) * cameraSpeed;
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
        camera.pos += glm::normalize(glm::cross(front, camera.up)) * cameraSpeed;

    camera.pos.y = 1.3f;
}

void updateRoom(const std::vector<Portal>& portals)
{
    for (const Portal& p : portals)
    {
        if (p.room != currentRoom)
            continue;

        float frontDist = glm::dot(camera.pos - p.pos, p.normal);

        if (isInPortalOpening(p, camera.pos) && frontDist < 0.0f)
        {
            const Portal& exit = portals[p.linkedPortal];
            glm::mat4 throughPortal = portalTransform(p, exit);

            camera.pos = glm::vec3(throughPortal * glm::vec4(camera.pos, 1.0f));
            camera.front = glm::normalize(glm::vec3(throughPortal * glm::vec4(camera.front, 0.0f)));
            camera.yaw = glm::degrees(atan2(camera.front.z, camera.front.x));

            currentRoom = exit.room;
            return;
        }
    }
}

void updateCollision(const std::vector<Room>& rooms, const std::vector<Portal>& portals)
{
    const float margin = 0.3f;
    glm::vec3 clamped = clampToRoom(rooms[currentRoom], camera.pos, margin);

    for (const Portal& p : portals)
    {
        if (p.room != currentRoom)
            continue;

        float frontDist = glm::dot(camera.pos - p.pos, p.normal);

        if (isInPortalOpening(p, camera.pos) && frontDist < 1.0f)
        {
            float wanted = glm::dot(camera.pos, p.normal);
            float actual = glm::dot(clamped, p.normal);
            clamped += p.normal * (wanted - actual);
        }
    }

    camera.pos = clamped;
}

void updateDoorSwap(std::vector<Portal>& portals)
{
    if (doorSwapped || currentRoom != 2)
        return;

    glm::vec3 toDoor = portals[3].pos - camera.pos;
    toDoor.y = 0.0f;
    float distance = glm::length(toDoor);

    if (distance < 5.0f)
        return;

    glm::vec3 look = camera.front;
    look.y = 0.0f;
    look = glm::normalize(look);

    if (glm::dot(look, toDoor / distance) > 0.0f)
        return;

    portals[3].linkedPortal = 1;
    doorSwapped = true;
}

glm::mat4 obliqueProjection(glm::mat4 proj, glm::vec4 clipPlane)
{
    glm::vec4 q;
    glm::vec4 c;

    q.x = (glm::sign(clipPlane.x) + proj[2][0]) / proj[0][0];
    q.y = (glm::sign(clipPlane.y) + proj[2][1]) / proj[1][1];
    q.z = -1.0f;
    q.w = (1.0f + proj[2][2]) / proj[3][2];

    c = clipPlane * (2.0f / glm::dot(clipPlane, q));

    proj[0][2] = c.x;
    proj[1][2] = c.y;
    proj[2][2] = c.z + 1.0f;
    proj[3][2] = c.w;

    return proj;
}

bool portalScreenRect(const Portal& p, const glm::mat4& viewProj, ScreenRect& rect)
{
    glm::vec3 up = glm::vec3(0.0f, 1.0f, 0.0f);
    glm::vec3 side = glm::normalize(glm::cross(p.normal, up));
    glm::vec3 halfWidth = side * (p.width * 0.5f);

    glm::vec3 corners[4] = {
        p.pos - halfWidth,
        p.pos + halfWidth,
        p.pos + halfWidth + up * p.height,
        p.pos - halfWidth + up * p.height
    };

    rect = { 1e9f, 1e9f, -1e9f, -1e9f };
    int behind = 0;

    for (const glm::vec3& c : corners)
    {
        glm::vec4 clip = viewProj * glm::vec4(c, 1.0f);
        if (clip.w <= 0.001f)
        {
            behind++;
            continue;
        }

        float x = clip.x / clip.w;
        float y = clip.y / clip.w;
        rect.minX = glm::min(rect.minX, x);
        rect.minY = glm::min(rect.minY, y);
        rect.maxX = glm::max(rect.maxX, x);
        rect.maxY = glm::max(rect.maxY, y);
    }

    if (behind == 4)
        return false;

    if (behind > 0)
        rect = { -1.0f, -1.0f, 1.0f, 1.0f };

    return true;
}

bool intersectRect(const ScreenRect& a, const ScreenRect& b, ScreenRect& out)
{
    out.minX = glm::max(a.minX, b.minX);
    out.minY = glm::max(a.minY, b.minY);
    out.maxX = glm::min(a.maxX, b.maxX);
    out.maxY = glm::min(a.maxY, b.maxY);
    return out.minX < out.maxX && out.minY < out.maxY;
}

void drawPortalQuad(Shader& shader, unsigned int vao, const glm::mat4& view, const glm::mat4& proj)
{
    shader.setMat4("view", view);
    shader.setMat4("projection", proj);
    shader.setMat4("model", glm::mat4(1.0f));
    glBindVertexArray(vao);
    glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
}

void drawLevel(Shader& shader,
    const std::vector<Room>& rooms,
    const std::vector<Portal>& portals,
    const std::vector<RoomMesh>& meshes,
    const std::vector<unsigned int>& portalVAOs,
    int roomIndex,
    const glm::mat4& view,
    const glm::mat4& proj,
    const glm::mat4& baseProj,
    const ScreenRect& visible,
    int level)
{
    shader.setMat4("view", view);
    shader.setMat4("projection", proj);

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glStencilFunc(GL_EQUAL, level, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);

    drawRoom(shader, rooms[roomIndex], meshes[roomIndex]);
    roomsDrawn++;

    if (level >= MAX_PORTAL_DEPTH)
        return;

    glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);
    glm::mat4 viewProj = baseProj * view;

    for (int i = 0; i < (int)portals.size(); i++)
    {
        const Portal& p = portals[i];
        if (p.room != roomIndex)
            continue;

        if (glm::dot(camPos - p.pos, p.normal) <= 0.0f)
            continue;

        ScreenRect portalRect;
        ScreenRect childVisible;
        if (!portalScreenRect(p, viewProj, portalRect))
            continue;
        if (!intersectRect(portalRect, visible, childVisible))
            continue;

        const Portal& exit = portals[p.linkedPortal];

        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDepthMask(GL_FALSE);
        glEnable(GL_DEPTH_TEST);
        glStencilFunc(GL_EQUAL, level, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
        drawPortalQuad(shader, portalVAOs[i], view, proj);

        glm::mat4 nextView = view * glm::inverse(portalTransform(p, exit));
        glm::vec4 nextPlane = glm::transpose(glm::inverse(nextView)) * portalExitPlane(exit);
        glm::mat4 nextProj = obliqueProjection(baseProj, nextPlane);

        drawLevel(shader, rooms, portals, meshes, portalVAOs, exit.room, nextView, nextProj, baseProj, childVisible, level + 1);

        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDepthMask(GL_FALSE);
        glDisable(GL_DEPTH_TEST);
        glStencilFunc(GL_EQUAL, level + 1, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_DECR);
        drawPortalQuad(shader, portalVAOs[i], view, proj);
    }

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

int main()
{
    _chdir("D:\\Reflected\\Reflected");

    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(WIDTH, HEIGHT, "Reflected", NULL, NULL);
    if (window == NULL)
    {
        std::cout << "Failed to create window" << std::endl;
        glfwTerminate();
        return -1;
    }
    glfwMakeContextCurrent(window);
    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
    glfwSetCursorPosCallback(window, mouse_callback);
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);

    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
    {
        std::cout << "Failed to initialize GLAD" << std::endl;
        return -1;
    }

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_STENCIL_TEST);

    float floorVertices[] = {
        -8.0f, 0.0f, -8.0f,  0.0f, 0.0f,  0.0f, 1.0f, 0.0f,
         8.0f, 0.0f, -8.0f,  2.0f, 0.0f,  0.0f, 1.0f, 0.0f,
         8.0f, 0.0f,  8.0f,  2.0f, 2.0f,  0.0f, 1.0f, 0.0f,
        -8.0f, 0.0f,  8.0f,  0.0f, 2.0f,  0.0f, 1.0f, 0.0f
    };

    unsigned int floorIndices[] = {
        0, 1, 2,  0, 2, 3
    };

    Shader roomShader("shader.vs", "shader.fs");

    unsigned int floorVAO, floorVBO, floorEBO;
    glGenVertexArrays(1, &floorVAO);
    glGenBuffers(1, &floorVBO);
    glGenBuffers(1, &floorEBO);
    glBindVertexArray(floorVAO);
    glBindBuffer(GL_ARRAY_BUFFER, floorVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(floorVertices), floorVertices, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, floorEBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(floorIndices), floorIndices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(5 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glBindVertexArray(0);

    unsigned int floorTexture = loadTexture("floor.jpg");
    unsigned int wallTexture = loadTexture("walls.jpg");
    unsigned int tileTexture = loadTexture("tiles.jpg");

    std::vector<Room> rooms;

    Room roomA = makeRoom(glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(1.0f, 1.0f, 1.0f), floorTexture, wallTexture);
    rooms.push_back(roomA);

    Room roomB = makeRoom(glm::vec3(0.0f, 0.0f, 60.0f), glm::vec3(1.0f, 2.0f, 1.0f), tileTexture, wallTexture);
    roomB.lightColor = glm::vec3(0.35f, 0.35f, 0.4f);
    roomB.grainAmount = 0.08f;
    roomB.fogColor = glm::vec3(0.12f, 0.65f, 0.22f);
    roomB.fogDensity = 0.08f;
    roomB.walkSpeed = 2.5f;
    roomB.fov = 70.0f;
    rooms.push_back(roomB);

    Room roomC = makeRoom(glm::vec3(100.0f, 0.0f, 0.0f), glm::vec3(1.0f, 1.0f, 1.0f), floorTexture, wallTexture);
    roomC.lightColor = glm::vec3(1.0f, 0.7f, 0.4f);
    roomC.fogColor = glm::vec3(0.0f, 0.0f, 0.0f);
    roomC.fogDensity = 0.04f;
    rooms.push_back(roomC);

    std::vector<Portal> portals = {
        { glm::vec3(8.0f, 0.0f, 0.0f),    glm::vec3(-1.0f, 0.0f, 0.0f), 2.0f, 3.5f, 0, 1 },
        { glm::vec3(0.0f, 0.0f, 52.0f),   glm::vec3(0.0f, 0.0f, 1.0f),  2.0f, 3.5f, 1, 0 },
        { glm::vec3(-8.0f, 0.0f, 0.0f),   glm::vec3(1.0f, 0.0f, 0.0f),  2.0f, 3.5f, 0, 3 },
        { glm::vec3(108.0f, 0.0f, 0.0f),  glm::vec3(-1.0f, 0.0f, 0.0f), 2.0f, 3.5f, 2, 2 },
        { glm::vec3(100.0f, 0.0f, -8.0f), glm::vec3(0.0f, 0.0f, 1.0f),  2.0f, 3.5f, 2, 5 },
        { glm::vec3(100.0f, 0.0f, 8.0f),  glm::vec3(0.0f, 0.0f, -1.0f), 2.0f, 3.5f, 2, 4 },
        { glm::vec3(-3.0f, 0.0f, 8.0f), glm::vec3(0.0f, 0.0f, -1.0f), 2.0f, 3.5f, 0, 1 },
        { glm::vec3(3.0f, 0.0f, 8.0f), glm::vec3(0.0f, 0.0f, -1.0f), 2.0f, 3.5f, 0, 3 }
    };

    std::vector<RoomMesh> meshes;
    for (int i = 0; i < (int)rooms.size(); i++)
        meshes.push_back(createRoomMesh(rooms[i], i, portals, floorVAO, rooms[i].floorTexture, rooms[i].wallTexture));

    std::vector<unsigned int> portalVAOs;
    for (const Portal& p : portals)
        portalVAOs.push_back(createPortalVAO(p));

    float fpsTimer = 0.0f;
    int fpsFrames = 0;

    while (!glfwWindowShouldClose(window))
    {
        float currentFrame = (float)glfwGetTime();
        deltaTime = currentFrame - lastFrame;
        lastFrame = currentFrame;

        processInput(window, rooms[currentRoom].walkSpeed);
        updateRoom(portals);
        updateCollision(rooms, portals);
        updateDoorSwap(portals);
        camera.fov += (rooms[currentRoom].fov - camera.fov) * glm::min(1.0f, deltaTime * 2.0f);

        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glDepthMask(GL_TRUE);
        glStencilMask(0xFF);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClearStencil(0);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

        glm::mat4 projection = glm::perspective(glm::radians(camera.fov), (float)WIDTH / HEIGHT, 0.1f, 100.0f);
        glm::mat4 view = glm::lookAt(camera.pos, camera.pos + camera.front, camera.up);

        roomShader.use();
        roomShader.setInt("texture1", 0);
        roomShader.setFloat("time", currentFrame);

        roomsDrawn = 0;
        ScreenRect fullScreen = { -1.0f, -1.0f, 1.0f, 1.0f };
        drawLevel(roomShader, rooms, portals, meshes, portalVAOs, currentRoom, view, projection, projection, fullScreen, 0);

        roomShader.setMat4("view", view);
        roomShader.setMat4("projection", projection);
        glStencilFunc(GL_EQUAL, 0, 0xFF);
        glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);

        for (const Portal& p : portals)
        {
            if (p.room == currentRoom && isInPortalGap(p, camera.pos))
            {
                const Portal& exit = portals[p.linkedPortal];
                glm::mat4 backThrough = glm::inverse(portalTransform(p, exit));
                drawRoom(roomShader, rooms[exit.room], meshes[exit.room], backThrough);
            }
        }

        fpsFrames++;
        fpsTimer += deltaTime;
        if (fpsTimer >= 0.5f)
        {
            int fps = (int)(fpsFrames / fpsTimer);
            std::string title = "Reflected | " + std::to_string(fps) + " fps | " + std::to_string(roomsDrawn) + " rooms drawn";
            glfwSetWindowTitle(window, title.c_str());
            fpsFrames = 0;
            fpsTimer = 0.0f;
        }

        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    glfwTerminate();
    return 0;
}