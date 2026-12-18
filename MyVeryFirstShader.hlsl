cbuffer TransformBuffer : register(b0)
{
    row_major float4x4 WVP;
    row_major float4x4 World;
};

struct VSInput
{
    float3 Position : POSITION;
    float4 Color : COLOR;
    float3 Normal : NORMAL;
};

struct PSInput
{
    float4 Position : SV_POSITION;
    float4 Color : COLOR;
    float3 Normal : NORMAL;
    float3 WorldPosition : TEXCOORD0;
};

PSInput VSMain(VSInput input)
{
    PSInput output;

    float4 position = float4(input.Position, 1.0f);

    output.Position = mul(position, WVP);

    output.WorldPosition = mul(position, World).xyz;

    output.Normal = mul(
        float4(input.Normal, 0.0f), World).xyz;

    output.Color = input.Color;

    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    float3 normal = normalize(input.Normal);

    float3 lightDirection =
        normalize(float3(1.0f, 1.0f, 1.0f));

    float3 cameraPosition =
        float3(0.0f, 0.0f, 2.5f);

    float3 viewDirection =
        normalize(cameraPosition - input.WorldPosition);

    // Фоновое освещение
    float ambient = 0.2f;

    // Диффузное освещение
    float diffuse = max(
        dot(normal, lightDirection), 0.0f);

    // Зеркальное освещение
    float specular = 0.0f;

    if (diffuse > 0.0f)
    {
        float3 reflectDirection =
            reflect(-lightDirection, normal);

        specular = pow(
            max(dot(reflectDirection, viewDirection), 0.0f),
            16.0f);
    }

    // Итоговое освещение
    float3 color =
        input.Color.rgb * (ambient + 0.6f * diffuse)
        + float3(1.0f, 1.0f, 1.0f) * 0.6f * specular;

    return float4(saturate(color), input.Color.a);
}