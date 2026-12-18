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
};

PSInput VSMain(VSInput input)
{
    PSInput output;

    output.Position = mul(
        float4(input.Position, 1.0f), WVP);

    output.Color = input.Color;

    output.Normal = mul(
        float4(input.Normal, 0.0f), World).xyz;

    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    float3 normal = normalize(input.Normal);

    float3 lightDirection =
        normalize(float3(1.0f, 1.0f, 1.0f));

    float ambient = 0.2f;

    float diffuse = max(
        dot(normal, lightDirection), 0.0f);

    float lighting = ambient + diffuse * 0.8f;

    return float4(
        input.Color.rgb * lighting,
        input.Color.a);
}