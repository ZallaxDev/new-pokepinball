// The OBJ exporter drops skin attributes. Read the GLB's Draco attribute IDs
// directly so pose weights stay attached to the right vertices at UV seams.
#include <draco/compression/decode.h>
#include <iostream>
#include <iterator>
#include <string>

int main(int argc, char **argv)
{
    if (argc != 4 && argc != 6)
        return 1;
    std::string bytes(std::istreambuf_iterator<char>(std::cin), {});
    draco::DecoderBuffer buffer;
    buffer.Init(bytes.data(), bytes.size());
    auto result = draco::Decoder().DecodeMeshFromBuffer(&buffer);
    if (!result.ok())
        return 1;
    const auto &mesh = *result.value();
    const draco::PointAttribute *attrs[5];
    const int sizes[] = {3, 2, 3, 4, 4};
    // An ID of -1 is an attribute the primitive lacks: it reads as zeros.
    for (int j = 0; j < argc - 1; ++j)
    {
        int id = std::stoi(argv[j + 1]);
        attrs[j] = id < 0 ? nullptr : mesh.GetAttributeByUniqueId(id);
        if (id >= 0 && (!attrs[j] || attrs[j]->num_components() > sizes[j]))
            return 1;
    }
    std::cout << mesh.num_points() << '\n' << std::fixed;
    for (unsigned i = 0; i < mesh.num_points(); ++i)
    {
        for (int j = 0; j < argc - 1; ++j)
        {
            float values[4] = {};
            // A shorter attribute (an RGB colour read as RGBA) leaves the rest zero.
            if (attrs[j] && !attrs[j]->ConvertValue<float>(attrs[j]->mapped_index(draco::PointIndex(i)),
                                                           attrs[j]->num_components(), values))
                return 1;
            for (int c = 0; c < sizes[j]; ++c)
                std::cout << values[c] << ' ';
        }
        std::cout << '\n';
    }
    for (unsigned i = 0; i < mesh.num_faces(); ++i)
    {
        const auto &f = mesh.face(draco::FaceIndex(i));
        std::cout << f[0].value() << ' ' << f[1].value() << ' ' << f[2].value() << '\n';
    }
}
